#include "bro/browser/ui/shortcuts_settings.h"

#import <AppKit/AppKit.h>

#include <utility>

#include "base/memory/weak_ptr.h"
#include "bro/browser/shortcuts/shortcut_event_mac.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

class KeyRecorderMac : public KeyRecorder {
 public:
  KeyRecorderMac(
      NSWindow* window,
      base::RepeatingCallback<void(const shortcuts::KeyPress&)> pressed)
      : pressed_(std::move(pressed)) {
    NSWindow* __weak weak_window = window;
    base::WeakPtr<KeyRecorderMac> self = weak_factory_.GetWeakPtr();
    // Before AppKit looks the keys up in the menus.
    monitor_ = [NSEvent
        addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                     handler:^NSEvent*(NSEvent* event) {
                                       if (!self || !weak_window ||
                                           event.window != weak_window) {
                                         return event;
                                       }
                                       if (!event.isARepeat) {
                                         // May end the recording: a copy.
                                         auto run = self->pressed_;
                                         run.Run(shortcuts::KeyPressFromEvent(
                                             event));
                                       }
                                       return nil;
                                     }];
  }
  ~KeyRecorderMac() override { [NSEvent removeMonitor:monitor_]; }

 private:
  base::RepeatingCallback<void(const shortcuts::KeyPress&)> pressed_;
  id __strong monitor_ = nil;
  base::WeakPtrFactory<KeyRecorderMac> weak_factory_{this};
};

}  // namespace

// static
std::unique_ptr<KeyRecorder> KeyRecorder::Start(
    views::Widget* widget,
    base::RepeatingCallback<void(const shortcuts::KeyPress&)> pressed) {
  return std::make_unique<KeyRecorderMac>(
      widget->GetNativeWindow().GetNativeNSWindow(), std::move(pressed));
}

}  // namespace bro
