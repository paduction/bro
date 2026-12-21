#include "bro/browser/ui/dev_events.h"

#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>

#include <array>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/sys_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/ui/dev_snapshot.h"
#include "ui/events/event.h"
#include "ui/events/event_utils.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

struct Step {
  double time = 0;
  std::string action;
  std::string arg;
};

// The pointer's last position, in screen coordinates (AppKit's).
NSPoint g_pointer = NSZeroPoint;

NSPoint ScreenPoint(NSWindow* window, const gfx::PointF& point) {
  const NSRect frame = window.frame;
  const CGFloat content_height = NSHeight(window.contentView.bounds);
  return NSMakePoint(NSMinX(frame) + point.x(),
                     NSMinY(frame) + content_height - point.y());
}

// The front-most window of ours under `screen` (a popup over the window, or
// the window itself).
NSWindow* WindowAt(NSPoint screen, NSWindow* fallback) {
  for (NSWindow* window in [NSApp orderedWindows]) {
    if (window.visible && NSPointInRect(screen, window.frame) &&
        !window.ignoresMouseEvents) {
      return window;
    }
  }
  return fallback;
}

void SendMouse(NSWindow* main,
               NSEventType type,
               NSPoint screen,
               int clicks,
               NSEventModifierFlags modifiers = 0,
               bool post = false) {
  NSWindow* window = WindowAt(screen, main);
  const NSPoint local = [window convertPointFromScreen:screen];
  NSEvent* event = [NSEvent mouseEventWithType:type
                                      location:local
                                 modifierFlags:modifiers
                                     timestamp:NSProcessInfo.processInfo
                                                   .systemUptime
                                  windowNumber:window.windowNumber
                                       context:nil
                                   eventNumber:0
                                    clickCount:clicks
                                      pressure:type == NSEventTypeLeftMouseUp
                                                   ? 0
                                                   : 1];
  g_pointer = screen;
  if (type == NSEventTypeOtherMouseDown || type == NSEventTypeOtherMouseUp) {
    // AppKit's constructor leaves the button at 0: the middle one is 2.
    CGEventRef cg = CGEventCreateCopy(event.CGEvent);
    CGEventSetIntegerValueField(cg, kCGMouseEventButtonNumber,
                                kCGMouseButtonCenter);
    event = [NSEvent eventWithCGEvent:cg];
    CFRelease(cg);
    if (type == NSEventTypeOtherMouseDown) {
      LOG(ERROR) << "Bro event-test: clic du milieu, bouton "
                 << event.buttonNumber << " fenêtre "
                 << (event.window == window ? "ok" : "autre");
    }
  }
  if (type == NSEventTypeLeftMouseDown) {
    LOG(ERROR) << "Bro event-test: clic dans "
               << base::SysNSStringToUTF8(NSStringFromClass([window class]))
               << " " << base::SysNSStringToUTF8(NSStringFromRect(window.frame))
               << (window == main ? " (fenêtre)" : " (popup)") << " -> "
               << base::SysNSStringToUTF8(NSStringFromClass(
                      [[window.contentView hitTest:local] class]))
               << " / "
               << base::SysNSStringToUTF8(NSStringFromClass(
                      [[window.contentView.superview hitTest:local] class]));
  }
  if (type == NSEventTypeMouseMoved && post) {
    // Through the application's queue, as the system's: its event monitors
    // see it (the hidden sidebar's left edge).
    [NSApp postEvent:event atStart:NO];
    return;
  }
  [window sendEvent:event];
}

// Presses, drags and releases go to Views directly: AppKit would not track a
// drag it didn't see begin (and a capture would wait for the real mouse).
void SendViewsMouse(NSWindow* main, ui::EventType type, NSPoint screen) {
  NSWindow* window = WindowAt(screen, main);
  views::Widget* widget = views::Widget::GetWidgetForNativeWindow(gfx::NativeWindow(window));
  if (!widget) {
    return;
  }
  const NSPoint local = [window convertPointFromScreen:screen];
  const gfx::Point point(local.x, NSHeight(window.contentView.bounds) - local.y);
  const bool moved = type == ui::EventType::kMouseMoved;
  ui::MouseEvent event(type, point, point, ui::EventTimeForNow(),
                       moved ? 0 : ui::EF_LEFT_MOUSE_BUTTON,
                       type == ui::EventType::kMouseDragged || moved
                           ? 0
                           : ui::EF_LEFT_MOUSE_BUTTON);
  g_pointer = screen;
  if (type == ui::EventType::kMouseDragged) {
    // The widget would take it for a move: it has no capture, the
    // application being in the background.
    widget->GetRootView()->OnMouseDragged(event);
  } else {
    widget->OnMouseEvent(&event);
  }
}

// One of a trackpad's scroll events (pixels, with its phases), built as the
// system's and sent through AppKit, as Chromium's tests do
// (cocoa_test_event_utils.mm).
void SendTrackpadScroll(NSWindow* window,
                        NSPoint screen,
                        int dx,
                        int dy,
                        CGScrollPhase phase,
                        CGMomentumScrollPhase momentum) {
  CGEventRef cg = CGEventCreateScrollWheelEvent(
      nullptr, kCGScrollEventUnitPixel, 2, dy, dx);
  // Quartz: top-left origin; eventWithCGEvent: then flips with the screen's
  // height, not the window's, and doesn't offset by its origin.
  const CGFloat primary = NSHeight(NSScreen.screens.firstObject.frame);
  const NSPoint local = [window convertPointFromScreen:screen];
  CGEventSetLocation(cg, CGPointMake(local.x, primary - local.y));
  CGEventSetFlags(cg, static_cast<CGEventFlags>(0));
  CGEventSetIntegerValueField(cg, kCGScrollWheelEventScrollPhase, phase);
  CGEventSetIntegerValueField(cg, kCGScrollWheelEventMomentumPhase, momentum);
  CGEventSetIntegerValueField(cg, kCGMouseEventWindowUnderMousePointer,
                              window.windowNumber);
  CGEventSetIntegerValueField(
      cg, kCGMouseEventWindowUnderMousePointerThatCanHandleThisEvent,
      window.windowNumber);
  NSEvent* event = [NSEvent eventWithCGEvent:cg];
  CFRelease(cg);
  [event setValue:window forKey:@"_window"];
  [window sendEvent:event];
}

// Two fingers sideways (`dx` points in all: negative to the left), then
// lifted, with a little momentum.
void SendSwipe(NSWindow* main, NSPoint screen, int dx) {
  NSWindow* window = WindowAt(screen, main);
  const NSPoint local = [window.contentView
      convertPoint:[window convertPointFromScreen:screen]
          fromView:nil];
  NSView* hit = [window.contentView hitTest:local];
  LOG(ERROR) << "Bro event-test: balayage " << dx << " dans "
             << base::SysNSStringToUTF8(NSStringFromClass([window class]))
             << " -> "
             << base::SysNSStringToUTF8(NSStringFromClass([hit class]));
  constexpr int kSteps = 10;
  SendTrackpadScroll(window, screen, 0, 0, kCGScrollPhaseMayBegin,
                     kCGMomentumScrollPhaseNone);
  SendTrackpadScroll(window, screen, dx / kSteps, 0, kCGScrollPhaseBegan,
                     kCGMomentumScrollPhaseNone);
  for (int i = 2; i <= kSteps; ++i) {
    SendTrackpadScroll(window, screen, dx / kSteps, i % 3 == 0 ? 1 : 0,
                       kCGScrollPhaseChanged, kCGMomentumScrollPhaseNone);
  }
  SendTrackpadScroll(window, screen, 0, 0, kCGScrollPhaseEnded,
                     kCGMomentumScrollPhaseNone);
  SendTrackpadScroll(window, screen, dx / 20, 0, static_cast<CGScrollPhase>(0),
                     kCGMomentumScrollPhaseBegin);
  SendTrackpadScroll(window, screen, dx / 40, 0, static_cast<CGScrollPhase>(0),
                     kCGMomentumScrollPhaseContinue);
  SendTrackpadScroll(window, screen, 0, 0, static_cast<CGScrollPhase>(0),
                     kCGMomentumScrollPhaseEnd);
}

unsigned short KeyCodeFor(char16_t c) {
  static constexpr std::array<unsigned short, 26> kLetters = {
      kVK_ANSI_A, kVK_ANSI_B, kVK_ANSI_C, kVK_ANSI_D, kVK_ANSI_E, kVK_ANSI_F,
      kVK_ANSI_G, kVK_ANSI_H, kVK_ANSI_I, kVK_ANSI_J, kVK_ANSI_K, kVK_ANSI_L,
      kVK_ANSI_M, kVK_ANSI_N, kVK_ANSI_O, kVK_ANSI_P, kVK_ANSI_Q, kVK_ANSI_R,
      kVK_ANSI_S, kVK_ANSI_T, kVK_ANSI_U, kVK_ANSI_V, kVK_ANSI_W, kVK_ANSI_X,
      kVK_ANSI_Y, kVK_ANSI_Z};
  if (c >= 'a' && c <= 'z') {
    return kLetters[c - 'a'];
  }
  if (c >= 'A' && c <= 'Z') {
    return kLetters[c - 'A'];
  }
  switch (c) {
    case ',':
      return kVK_ANSI_Comma;
    case ' ':
      return kVK_Space;
    case '\r':
      return kVK_Return;
    case 0x1B:
      return kVK_Escape;
    case '\t':
      return kVK_Tab;
    case 0x7F:
      return kVK_Delete;
  }
  return 0;
}

void SendKey(NSWindow* main, char16_t c) {
  // The key window, else our front-most one (the application is in the
  // background while tested).
  NSWindow* window = NSApp.keyWindow;
  for (NSWindow* ordered in [NSApp orderedWindows]) {
    if (!window && ordered.visible && ordered.canBecomeKeyWindow) {
      window = ordered;
    }
  }
  window = window ? window : main;
  NSString* chars = [NSString stringWithCharacters:reinterpret_cast<unichar*>(&c)
                                            length:1];
  for (NSEventType type : {NSEventTypeKeyDown, NSEventTypeKeyUp}) {
    NSEvent* event = [NSEvent keyEventWithType:type
                                      location:NSZeroPoint
                                 modifierFlags:0
                                     timestamp:NSProcessInfo.processInfo
                                                   .systemUptime
                                  windowNumber:window.windowNumber
                                       context:nil
                                    characters:chars
                   charactersIgnoringModifiers:chars
                                     isARepeat:NO
                                       keyCode:KeyCodeFor(c)];
    [window sendEvent:event];
  }
  LOG(ERROR) << "Bro event-test: touche " << static_cast<int>(c) << " -> "
             << base::SysNSStringToUTF8(
                    NSStringFromClass([window.firstResponder class]));
}

// ⌘ and a letter, as AppKit sends a shortcut: to the key window's
// performKeyEquivalent: (Chromium's command dispatcher), then to the main
// menu.
void SendCommandKey(NSWindow* main, char16_t c) {
  NSWindow* window = NSApp.keyWindow ? NSApp.keyWindow : main;
  NSString* chars = [NSString stringWithCharacters:reinterpret_cast<unichar*>(&c)
                                            length:1];
  NSEvent* event = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                    location:NSZeroPoint
                               modifierFlags:NSEventModifierFlagCommand
                                   timestamp:NSProcessInfo.processInfo
                                                 .systemUptime
                                windowNumber:window.windowNumber
                                     context:nil
                                  characters:chars
                 charactersIgnoringModifiers:chars
                                   isARepeat:NO
                                     keyCode:KeyCodeFor(c)];
  const bool by_window = [window performKeyEquivalent:event];
  const bool by_menu = !by_window && [NSApp.mainMenu performKeyEquivalent:event];
  LOG(ERROR) << "Bro event-test: ⌘" << static_cast<char>(c) << " -> "
             << (by_window ? "fenêtre" : by_menu ? "menu" : "personne");
}

// "ctrl+shift+d", "ctrl+1": the key's place on the keyboard, read with the
// Mac's own layout. kQueue: through the application's queue, where its event
// monitors see it (the shortcuts' recorder). kEquivalent: as a key equivalent,
// which AppKit only tries in the active application. kWindow: to the window.
enum class KeyRoute { kQueue, kEquivalent, kWindow };

void SendShortcut(NSWindow* window, const std::string& arg, KeyRoute route) {
  static constexpr auto kDigits = std::to_array<int>(
      {kVK_ANSI_0, kVK_ANSI_1, kVK_ANSI_2, kVK_ANSI_3, kVK_ANSI_4, kVK_ANSI_5,
       kVK_ANSI_6, kVK_ANSI_7, kVK_ANSI_8, kVK_ANSI_9});
  NSUInteger flags = 0;
  int key = 0;
  for (const std::string& part : base::SplitString(
           arg, "+", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (part == "cmd") {
      flags |= NSEventModifierFlagCommand;
    } else if (part == "ctrl") {
      flags |= NSEventModifierFlagControl;
    } else if (part == "alt") {
      flags |= NSEventModifierFlagOption;
    } else if (part == "shift") {
      flags |= NSEventModifierFlagShift;
    } else if (base::IsAsciiDigit(part[0])) {
      key = kDigits[part[0] - '0'];
    } else {
      key = KeyCodeFor(part[0]);
    }
  }
  for (const bool down : {true, false}) {
    CGEventRef cg = CGEventCreateKeyboardEvent(
        nullptr, static_cast<CGKeyCode>(key), down);
    CGEventSetFlags(cg, static_cast<CGEventFlags>(flags));
    NSEvent* event = [NSEvent eventWithCGEvent:cg];
    CFRelease(cg);
    [event setValue:window forKey:@"_window"];
    if (route == KeyRoute::kQueue) {
      [NSApp postEvent:event atStart:NO];
    } else if (route == KeyRoute::kWindow) {
      [window sendEvent:event];
    } else if (down) {
      const bool by_window = [window performKeyEquivalent:event];
      const bool by_menu =
          !by_window && [NSApp.mainMenu performKeyEquivalent:event];
      LOG(ERROR) << "Bro event-test: " << arg << " -> "
                 << (by_window ? "fenêtre" : by_menu ? "menu" : "personne");
    }
  }
}

std::optional<gfx::PointF> ParsePoint(std::string arg) {
  if (arg.starts_with("@")) {
    arg = arg.substr(1);
  }
  const std::vector<std::string> xy = base::SplitString(
      arg, ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  double x = 0, y = 0;
  if (xy.size() != 2 || !base::StringToDouble(xy[0], &x) ||
      !base::StringToDouble(xy[1], &y)) {
    return std::nullopt;
  }
  return gfx::PointF(x, y);
}

void Run(base::WeakPtr<views::Widget> widget, Step step) {
  if (!widget) {
    return;
  }
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  LOG(ERROR) << "Bro event-test: " << step.action << " " << step.arg;
  if (step.action == "front") {
    // Over the other apps' windows (an occluded window draws nothing), its
    // other windows (the onboarding) over it.
    [window orderFrontRegardless];
    for (NSWindow* other in NSApp.windows) {
      if (other != window && other.visible && !other.parentWindow) {
        [other orderFrontRegardless];
      }
    }
    return;
  }
  if (step.action == "back") {
    for (NSWindow* other in NSApp.windows) {
      if (other.visible && !other.parentWindow) {
        [other orderBack:nil];
      }
    }
    return;
  }
  if (step.action == "menu") {
    // A main menu item, by its title, as if chosen.
    for (NSMenuItem* top in NSApp.mainMenu.itemArray) {
      for (NSMenuItem* item in top.submenu.itemArray) {
        // Its start is enough ("Bro Settings" for "Bro Settings…": the
        // switch's value is ASCII).
        if (!step.arg.empty() &&
            base::StartsWith(base::SysNSStringToUTF8(item.title), step.arg)) {
          // Sent to the window, as when it is the key one (it is not: the
          // application is in the background).
          LOG(ERROR) << "Bro event-test: menu "
                     << base::SysNSStringToUTF8(top.submenu.title) << " > "
                     << step.arg << " -> "
                     << [NSApp sendAction:item.action
                                       to:item.target ? item.target : window
                                     from:item];
          return;
        }
      }
    }
    LOG(ERROR) << "Bro event-test: pas de menu " << step.arg;
    return;
  }
  if (step.action == "shot") {
    SaveWidgetSnapshot(widget.get(), base::FilePath(step.arg));
    return;
  }
  // "wshot NAME PATH": the window whose widget is named NAME (BroSettings…).
  if (step.action == "wshot") {
    const size_t space = step.arg.find(' ');
    const std::string name = step.arg.substr(0, space);
    for (NSWindow* other in [NSApp windows]) {
      views::Widget* found =
          views::Widget::GetWidgetForNativeWindow(gfx::NativeWindow(other));
      if (found && found->GetName() == name && space != std::string::npos) {
        SaveWidgetSnapshot(found, base::FilePath(step.arg.substr(space + 1)));
        return;
      }
    }
    LOG(ERROR) << "Bro event-test: pas de fenêtre " << name;
    return;
  }
  // "close NAME": the red button of that window, as pressed.
  if (step.action == "close") {
    for (NSWindow* other in [NSApp windows]) {
      views::Widget* found =
          views::Widget::GetWidgetForNativeWindow(gfx::NativeWindow(other));
      if (found && found->GetName() == step.arg) {
        NSButton* button = [other standardWindowButton:NSWindowCloseButton];
        const NSPoint center = [button
            convertPoint:NSMakePoint(NSMidX(button.bounds),
                                     NSMidY(button.bounds))
                  toView:nil];
        LOG(ERROR) << "Bro event-test: bouton rouge "
                   << base::SysNSStringToUTF8(NSStringFromPoint(center))
                   << (button.enabled ? " actif" : " inactif") << " sous "
                   << base::SysNSStringToUTF8(NSStringFromClass(
                          [[other.contentView.superview hitTest:center] class]));
        [button performClick:nil];
        return;
      }
    }
    return;
  }
  // "zoom NAME": as a double click on that window's title bar.
  // "fill NAME": the same, when the system's setting is to fill the screen.
  if (step.action == "zoom" || step.action == "fill") {
    for (NSWindow* other in [NSApp windows]) {
      views::Widget* found =
          views::Widget::GetWidgetForNativeWindow(gfx::NativeWindow(other));
      if (found && found->GetName() == step.arg) {
        const SEL fill = NSSelectorFromString(@"_zoomFill:");
        if (step.action == "fill" && [other respondsToSelector:fill]) {
          [NSApp sendAction:fill to:other from:nil];
        } else {
          [other performZoom:nil];
        }
        return;
      }
    }
    return;
  }
  if (step.action == "key") {
    static const std::pair<const char*, char16_t> kNames[] = {
        {"space", ' '}, {"return", '\r'}, {"escape", 0x1B},
        {"tab", '\t'},  {"delete", 0x7F}};
    for (const auto& [name, c] : kNames) {
      if (step.arg == name) {
        SendKey(window, c);
        return;
      }
    }
    if (step.arg.size() == 1) {
      SendKey(window, step.arg[0]);
    }
    return;
  }
  if (step.action == "cmd" && step.arg.size() == 1) {
    SendCommandKey(window, step.arg[0]);
    return;
  }
  if (step.action == "shortcut") {
    SendShortcut(window, step.arg, KeyRoute::kEquivalent);
    return;
  }
  // "keys ctrl+d": as the window gets a key that no menu took (the page may
  // take it first).
  if (step.action == "keys") {
    SendShortcut(window, step.arg, KeyRoute::kWindow);
    return;
  }
  // "wshortcut NAME ctrl+j": to the window whose widget is named NAME;
  // "wkeys": the same, right to the window (Bro in the background).
  if (step.action == "wshortcut" || step.action == "wkeys") {
    const size_t space = step.arg.find(' ');
    for (NSWindow* other in [NSApp windows]) {
      views::Widget* found =
          views::Widget::GetWidgetForNativeWindow(gfx::NativeWindow(other));
      if (found && found->GetName() == step.arg.substr(0, space) &&
          space != std::string::npos) {
        SendShortcut(other, step.arg.substr(space + 1),
                     step.action == "wkeys" ? KeyRoute::kWindow
                                            : KeyRoute::kQueue);
        return;
      }
    }
    LOG(ERROR) << "Bro event-test: pas de fenêtre " << step.arg;
    return;
  }
  if (step.action == "text") {
    for (char c : step.arg) {
      SendKey(window, c);
    }
    return;
  }
  // "wclick NAME X,Y": in the window whose widget is named NAME, even under
  // a dialog.
  if (step.action == "wclick") {
    const std::vector<std::string> parts = base::SplitString(
        step.arg, " ", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
    const std::optional<gfx::PointF> at =
        parts.size() == 2 ? ParsePoint(parts[1]) : std::nullopt;
    for (NSWindow* other in [NSApp windows]) {
      views::Widget* found =
          views::Widget::GetWidgetForNativeWindow(gfx::NativeWindow(other));
      if (at && found && found->GetName() == parts[0]) {
        // Opened by a background application, it may be under the main one.
        [other orderFrontRegardless];
        const NSPoint place = ScreenPoint(other, *at);
        SendMouse(other, NSEventTypeMouseMoved, place, 0);
        SendMouse(other, NSEventTypeLeftMouseDown, place, 1);
        SendMouse(other, NSEventTypeLeftMouseUp, place, 1);
        return;
      }
    }
    LOG(ERROR) << "Bro event-test: pas de fenêtre " << step.arg;
    return;
  }
  const std::optional<gfx::PointF> point = ParsePoint(step.arg);
  if (!point) {
    return;
  }
  // "@X,Y": in our front-most window (the onboarding), not the browser's.
  NSWindow* base = window;
  if (step.arg.starts_with("@")) {
    for (NSWindow* ordered in [NSApp orderedWindows]) {
      if (base == window && ordered.visible) {
        base = ordered;
      }
    }
  }
  const NSPoint screen = ScreenPoint(base, *point);
  if (step.action == "down") {
    SendViewsMouse(window, ui::EventType::kMousePressed, screen);
  } else if (step.action == "up") {
    SendViewsMouse(window, ui::EventType::kMouseReleased, screen);
  } else if (step.action == "hover") {
    SendViewsMouse(window, ui::EventType::kMouseMoved, screen);
  } else if (step.action == "move" || step.action == "drag") {
    // Eight steps from the last position, as a hand would.
    const NSPoint from = g_pointer;
    for (int i = 1; i <= 8; ++i) {
      const NSPoint at = NSMakePoint(from.x + (screen.x - from.x) * i / 8,
                                     from.y + (screen.y - from.y) * i / 8);
      if (step.action == "drag") {
        SendViewsMouse(window, ui::EventType::kMouseDragged, at);
      } else {
        SendMouse(window, NSEventTypeMouseMoved, at, 0, 0, /*post=*/true);
      }
    }
  } else if (step.action == "rclick") {
    SendMouse(window, NSEventTypeMouseMoved, screen, 0);
    SendMouse(window, NSEventTypeRightMouseDown, screen, 1);
    SendMouse(window, NSEventTypeRightMouseUp, screen, 1);
  } else if (step.action == "wheelleft" || step.action == "wheelright" ||
             step.action == "wheeldown" || step.action == "wheelup") {
    // A notch of a mouse's sideways wheel (lines, no phase; down and up:
    // ten lines of the usual wheel), converted as
    // the system's, then to Views (AppKit would place it in the screen).
    SendMouse(window, NSEventTypeMouseMoved, screen, 0);
    NSWindow* target = WindowAt(screen, window);
    views::Widget* target_widget =
        views::Widget::GetWidgetForNativeWindow(gfx::NativeWindow(target));
    const int vertical = step.action == "wheeldown" ? -10
                         : step.action == "wheelup" ? 10
                                                    : 0;
    const int sideways = step.action == "wheelleft"    ? 1
                         : step.action == "wheelright" ? -1
                                                       : 0;
    CGEventRef cg = CGEventCreateScrollWheelEvent(
        nullptr, kCGScrollEventUnitLine, 2, vertical, sideways);
    NSEvent* native = [NSEvent eventWithCGEvent:cg];
    CFRelease(cg);
    if (!target_widget) {
      return;
    }
    ui::ScrollEvent event((base::apple::OwnedNSEvent(native)));
    const NSPoint local = [target convertPointFromScreen:screen];
    event.set_location(
        gfx::Point(local.x, NSHeight(target.contentView.bounds) - local.y));
    LOG(ERROR) << "Bro event-test: molette " << event.x_offset() << ","
               << event.y_offset() << " phase "
               << static_cast<int>(event.momentum_phase());
    target_widget->OnScrollEvent(&event);
  } else if (step.action == "swipeleft" || step.action == "swiperight") {
    SendMouse(window, NSEventTypeMouseMoved, screen, 0);
    SendSwipe(window, screen, step.action == "swipeleft" ? -120 : 120);
  } else if (step.action == "mclick") {
    // The middle button ("other", number 2 for AppKit).
    SendMouse(window, NSEventTypeMouseMoved, screen, 0);
    SendMouse(window, NSEventTypeOtherMouseDown, screen, 1);
    SendMouse(window, NSEventTypeOtherMouseUp, screen, 1);
  } else if (step.action == "click" || step.action == "dblclick" ||
             step.action == "sclick") {
    SendMouse(window, NSEventTypeMouseMoved, screen, 0);
    const int count = step.action == "dblclick" ? 2 : 1;
    const NSEventModifierFlags modifiers =
        step.action == "sclick" ? NSEventModifierFlagShift : 0;
    for (int i = 1; i <= count; ++i) {
      SendMouse(window, NSEventTypeLeftMouseDown, screen, i, modifiers);
      SendMouse(window, NSEventTypeLeftMouseUp, screen, i, modifiers);
    }
  }
}

}  // namespace

void RunEventTest(views::Widget* widget, const std::string& script) {
  // In the background, App Nap would delay timers and frames: the test
  // would see what the user never does.
  static id activity = [NSProcessInfo.processInfo
      beginActivityWithOptions:NSActivityUserInitiated |
                               NSActivityLatencyCritical
                        reason:@"Bro event test"];
  (void)activity;
  for (const std::string& part : base::SplitString(
           script, ";", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    const size_t colon = part.find(':');
    const size_t space = part.find(' ', colon);
    double time = 0;
    if (colon == std::string::npos ||
        !base::StringToDouble(part.substr(0, colon), &time)) {
      continue;
    }
    Step step;
    step.time = time;
    step.action = part.substr(colon + 1, space == std::string::npos
                                             ? std::string::npos
                                             : space - colon - 1);
    if (space != std::string::npos) {
      step.arg = part.substr(space + 1);
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, base::BindOnce(&Run, widget->GetWeakPtr(), step),
        base::Seconds(time));
  }
}

}  // namespace bro
