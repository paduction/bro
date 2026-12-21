#include "bro/browser/ui/onboarding.h"

#import <AppKit/AppKit.h>

#include "ui/views/widget/widget.h"

namespace bro {

void PrepareOnboardingWindow(views::Widget* widget) {
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  // Frameless (the page draws the window and its buttons), but its yellow
  // and green buttons still minimize it and put it in full screen.
  window.styleMask |= NSWindowStyleMaskMiniaturizable;
  window.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;
}

void ConcealWindowForOnboarding(views::Widget* widget, bool conceal) {
  widget->GetNativeWindow().GetNativeNSWindow().alphaValue = conceal ? 0 : 1;
}

void InvalidateOnboardingShadow(views::Widget* widget) {
  [widget->GetNativeWindow().GetNativeNSWindow() invalidateShadow];
}

}  // namespace bro
