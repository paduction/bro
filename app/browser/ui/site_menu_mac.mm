#include "bro/browser/ui/site_menu.h"

#import <AppKit/AppKit.h>

#include "base/strings/sys_string_conversions.h"
#include "net/base/apple/url_conversions.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

// Gives an e-mail its subject.
@interface BroShareSubject : NSObject <NSSharingServicePickerDelegate>
@property(nonatomic, copy) NSString* subject;
@end

@implementation BroShareSubject
@synthesize subject = _subject;
- (void)sharingServicePicker:(NSSharingServicePicker*)picker
     didChooseSharingService:(NSSharingService*)service {
  service.subject = self.subject;
}
@end

namespace bro {

namespace {

void ShowPicker(views::View* anchor, NSArray* items, NSString* subject) {
  views::Widget* widget = anchor->GetWidget();
  if (!widget) {
    return;
  }
  NSView* view = widget->GetNativeWindow().GetNativeNSWindow().contentView;
  if (!view) {
    return;
  }
  // Views count from the top of the window, AppKit from the bottom.
  const gfx::Rect bounds =
      anchor->ConvertRectToWidget(anchor->GetLocalBounds());
  const CGFloat y = view.isFlipped
                        ? bounds.y()
                        : NSHeight(view.bounds) - bounds.bottom();
  // Kept while it shows.
  static NSSharingServicePicker* __strong picker = nil;
  static BroShareSubject* __strong delegate = nil;
  picker = [[NSSharingServicePicker alloc] initWithItems:items];
  delegate = nil;
  if (subject) {
    delegate = [[BroShareSubject alloc] init];
    delegate.subject = subject;
    picker.delegate = delegate;
  }
  [picker showRelativeToRect:NSMakeRect(bounds.x(), y, bounds.width(),
                                        bounds.height())
                      ofView:view
               preferredEdge:view.isFlipped ? NSRectEdgeMaxY : NSRectEdgeMinY];
}

}  // namespace

void SharePage(views::View* anchor,
               const GURL& url,
               const std::u16string& title) {
  if (NSURL* link = net::NSURLWithGURL(url)) {
    ShowPicker(anchor, @[ link ], nil);
  }
}

void ShareLink(views::View* anchor,
               const GURL& url,
               const std::u16string& words,
               const std::u16string& subject) {
  if (NSURL* link = net::NSURLWithGURL(url)) {
    ShowPicker(anchor, @[ base::SysUTF16ToNSString(words), link ],
               base::SysUTF16ToNSString(subject));
  }
}

}  // namespace bro
