// The chosen icon in the Dock while Bro is closed (app_icon.h). The Dock
// loads this plug-in (NSDockTilePlugIn) for the Bro kept in it, reads the
// choice Bro wrote in its defaults and draws it; with the classic icon, it
// draws nothing: macOS shows the app's own. Bro draws its icon itself while
// it runs.

#import <AppKit/AppKit.h>

static NSString* const kDomain = @"app.bro.Bro";
static NSString* const kKey = @"BroDockIcon";
static NSString* const kChanged = @"app.bro.Bro.DockIconChanged";

@interface BroDockTile : NSObject <NSDockTilePlugIn>
@end

@implementation BroDockTile {
  NSDockTile* _tile;
  id _observer;
}

- (void)setDockTile:(NSDockTile*)tile {
  if (_observer) {
    [NSDistributedNotificationCenter.defaultCenter removeObserver:_observer];
    _observer = nil;
  }
  _tile = tile;
  if (!tile) {
    return;
  }
  __weak BroDockTile* weakSelf = self;
  _observer = [NSDistributedNotificationCenter.defaultCenter
      addObserverForName:kChanged
                  object:nil
                   queue:NSOperationQueue.mainQueue
              usingBlock:^(NSNotification* notification) {
                [weakSelf draw];
              }];
  [self draw];
}

- (void)draw {
  CFPreferencesAppSynchronize((__bridge CFStringRef)kDomain);
  id value = CFBridgingRelease(CFPreferencesCopyAppValue(
      (__bridge CFStringRef)kKey, (__bridge CFStringRef)kDomain));
  NSImage* image = nil;
  if ([value isKindOfClass:NSString.class] && [value length]) {
    NSURL* url = [[NSBundle bundleForClass:self.class]
        URLForResource:[value lastPathComponent]
         withExtension:@"png"];
    image = url ? [[NSImage alloc] initWithContentsOfURL:url] : nil;
  }
  if (image) {
    NSImageView* view = [NSImageView imageViewWithImage:image];
    view.frame = NSMakeRect(0, 0, _tile.size.width, _tile.size.height);
    view.imageScaling = NSImageScaleProportionallyUpOrDown;
    _tile.contentView = view;
  } else {
    _tile.contentView = nil;
  }
  [_tile display];
}

- (void)dealloc {
  if (_observer) {
    [NSDistributedNotificationCenter.defaultCenter removeObserver:_observer];
  }
}

@end
