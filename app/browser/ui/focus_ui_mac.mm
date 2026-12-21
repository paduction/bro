#include "bro/browser/ui/focus_ui.h"

#import <AppKit/AppKit.h>

#include "ui/views/widget/widget.h"

namespace bro {

void SetWindowButtonsHidden(views::Widget* widget, bool hidden) {
  NSWindow* window = widget ? widget->GetNativeWindow().GetNativeNSWindow()
                            : nil;
  for (NSWindowButton type :
       {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
    [[window standardWindowButton:type] setHidden:hidden];
  }
}

void PlayFocusChime() {
  [[NSSound soundNamed:@"Glass"] play];
}

}  // namespace bro
