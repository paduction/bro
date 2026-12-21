#include "bro/browser/ui/ai_mac.h"

#import <AppKit/AppKit.h>

#include "ui/gfx/native_ui_types.h"
#include "ui/views/widget/widget.h"

namespace bro {

bool IsLowPowerMode() {
  return NSProcessInfo.processInfo.lowPowerModeEnabled;
}

void IgnorePointer(views::Widget* widget) {
  widget->GetNativeWindow().GetNativeNSWindow().ignoresMouseEvents = YES;
}

}  // namespace bro
