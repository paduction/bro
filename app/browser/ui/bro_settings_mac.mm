#include "bro/browser/ui/bro_settings.h"

#import <AppKit/AppKit.h>

#include "ui/views/widget/widget.h"

namespace bro {

void PrepareSettingsWindow(views::Widget* widget) {
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  // The content runs under a transparent title bar: Bro's bar goes up to the
  // window's top, the traffic lights on it. No toolbar to make their band
  // taller: with one, the band is laid out 8 pt tall, and the lights, drawn
  // under it, get no click.
  window.titlebarAppearsTransparent = YES;
  window.titleVisibility = NSWindowTitleHidden;
  window.styleMask |= NSWindowStyleMaskFullSizeContentView;
  window.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
  [window standardWindowButton:NSWindowZoomButton].enabled = NO;
}

}  // namespace bro
