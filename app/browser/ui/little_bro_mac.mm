#include "bro/browser/ui/little_bro.h"

#import <AppKit/AppKit.h>
#include <Carbon/Carbon.h>
#import <QuartzCore/QuartzCore.h>

#include <optional>
#include <utility>

#include "base/functional/callback.h"
#include "base/location.h"
#include "base/no_destructor.h"
#include "base/strings/sys_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#import "components/remote_cocoa/app_shim/native_widget_mac_nswindow.h"
#include "components/remote_cocoa/common/native_widget_ns_window.mojom.h"
#include "ui/gfx/mac/menu_text_elider_mac.h"
#include "ui/views/widget/native_widget_mac.h"
#include "ui/views/widget/widget.h"

@interface BroLittleBroWindow : NativeWidgetMacNSWindow
- (void)setGliding:(base::RepeatingCallback<void(bool)>)gliding;
@end

@implementation BroLittleBroWindow {
  base::RepeatingCallback<void(bool)> _gliding;
  int _glides;
}

- (void)setGliding:(base::RepeatingCallback<void(bool)>)gliding {
  _gliding = std::move(gliding);
}

// AppKit's own animation runs its loop until the end, and Chromium draws
// nothing meanwhile: the page kept its width, against the left edge, while the
// right one (and the actions beside it) went away. The animator's leaves the
// main loop running.
- (void)setFrame:(NSRect)frame display:(BOOL)display animate:(BOOL)animate {
  if (!animate || !self.visible ||
      NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) {
    [super setFrame:frame display:display animate:NO];
    return;
  }
  ++_glides;
  _gliding.Run(true);
  [NSAnimationContext
      runAnimationGroup:^(NSAnimationContext* context) {
        context.duration = [self animationResizeTime:frame];
        context.timingFunction = [CAMediaTimingFunction
            functionWithName:kCAMediaTimingFunctionEaseInEaseOut];
        [[self animator] setFrame:frame display:YES];
      }
      completionHandler:^{
        if (--self->_glides == 0) {
          self->_gliding.Run(false);
        }
      }];
}

@end

namespace bro {

namespace {

// The registered ⌥⌘N (or the user's), its keys, and what it runs.
EventHotKeyRef g_hot_key = nullptr;
std::pair<UInt32, UInt32> g_hot_key_keys;

base::RepeatingClosure& HotKeyAction() {
  static base::NoDestructor<base::RepeatingClosure> action;
  return *action;
}

OSStatus OnHotKey(EventHandlerCallRef, EventRef, void*) {
  // On the main thread (the application's event target): run after the
  // event.
  if (HotKeyAction()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, HotKeyAction());
  }
  return noErr;
}

class LittleBroNativeWidget : public views::NativeWidgetMac {
 public:
  LittleBroNativeWidget(views::Widget* widget,
                        base::RepeatingCallback<void(bool)> gliding)
      : views::NativeWidgetMac(widget), gliding_(std::move(gliding)) {}

 protected:
  // views::NativeWidgetMac:
  NativeWidgetMacNSWindow* CreateNSWindow(
      const remote_cocoa::mojom::CreateWindowParams* params) override {
    // As NativeWidgetNSWindowBridge::CreateNSWindow()'s default one.
    BroLittleBroWindow* window =
        [[BroLittleBroWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1, 1)
                                              styleMask:params->style_mask
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    window.releasedWhenClosed = NO;
    if (params->animation_enabled) {
      window.animationBehavior = NSWindowAnimationBehaviorDocumentWindow;
    }
    [window setGliding:gliding_];
    return window;
  }

 private:
  base::RepeatingCallback<void(bool)> gliding_;
};

}  // namespace

views::NativeWidget* CreateLittleBroNativeWidget(
    views::Widget* widget,
    base::RepeatingCallback<void(bool)> gliding) {
  return new LittleBroNativeWidget(widget, std::move(gliding));
}

void SetLittleBroHotKey(const std::optional<shortcuts::Shortcut>& shortcut,
                        base::RepeatingClosure run) {
  HotKeyAction() = std::move(run);
  const std::optional<int> key_code =
      shortcut ? shortcuts::KeyCodeFor(shortcut->key,
                                       shortcuts::CurrentKeyboardLayout())
               : std::nullopt;
  std::pair<UInt32, UInt32> keys;
  if (key_code) {
    keys.first = static_cast<UInt32>(*key_code);
    keys.second =
        (shortcut->modifiers & shortcuts::kCommand ? cmdKey : 0) |
        (shortcut->modifiers & shortcuts::kOption ? optionKey : 0) |
        (shortcut->modifiers & shortcuts::kControl ? controlKey : 0) |
        (shortcut->modifiers & shortcuts::kShift ? shiftKey : 0);
  }
  if (g_hot_key && key_code && keys == g_hot_key_keys) {
    return;
  }
  if (g_hot_key) {
    UnregisterEventHotKey(g_hot_key);
    g_hot_key = nullptr;
  }
  if (!key_code) {
    return;
  }
  g_hot_key_keys = keys;
  static bool handler_installed = false;
  if (!handler_installed) {
    const EventTypeSpec type = {kEventClassKeyboard, kEventHotKeyPressed};
    InstallApplicationEventHandler(NewEventHandlerUPP(OnHotKey), 1, &type,
                                   nullptr, nullptr);
    handler_installed = true;
  }
  // No permission needed; fails if another app has it (then the shortcut still
  // works in Bro, through its menu).
  const EventHotKeyID id = {'BroL', 1};
  RegisterEventHotKey(keys.first, keys.second, id, GetApplicationEventTarget(),
                      0, &g_hot_key);
}

void PrepareLittleBroWindow(views::Widget* widget) {
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  // Frameless, but resizable from its edges, and in full screen as a window
  // of its own.
  window.styleMask |=
      NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable;
  window.minSize = NSMakeSize(520, 360);
  window.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;
  // A link from another app: Bro comes forward with it.
  [NSApp activateIgnoringOtherApps:YES];
}

void ListLittleBroWindow(views::Widget* widget, const std::u16string& title) {
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  if (!window) {
    return;
  }
  window.excludedFromWindowsMenu = NO;
  // Added when not there yet, renamed otherwise; AppKit takes it out when
  // the window closes.
  [NSApp changeWindowsItem:window
                     title:base::SysUTF16ToNSString(
                               gfx::ElideMenuItemTitle(title))
                  filename:NO];
}

}  // namespace bro
