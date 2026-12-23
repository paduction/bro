#include "bro/browser/webkit/webkit_page.h"

#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#import <WebKit/WebKit.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/hash/sha1.h"
#include "base/no_destructor.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/sys_string_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/spaces/space_partitions.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/webkit/webkit_media_script.h"
#include "bro/browser/webkit/webkit_sites.h"
#include "components/download/public/common/download_url_parameters.h"
#include "components/zoom/zoom_controller.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/download_request_utils.h"
#include "content/public/browser/favicon_status.h"
#include "content/public/browser/invalidate_type.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/web_contents.h"
#include "net/base/apple/url_conversions.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/image/image.h"

using bro::webkit::WebKitPage;

namespace {

// Safari's own tokens, with this Mac's version: without them Spotify serves a
// reduced page (docs/WEBKIT-DRM.md, 1.2).
NSString* SafariProduct() {
  static NSString* const product = [] {
    NSString* version = nil;
    for (NSString* path in @[
           @"/Applications/Safari.app",
           // clang-format off
           @"/System/Volumes/Preboot/Cryptexes/App/System/Applications/Safari.app"
           // clang-format on
         ]) {
      version = [NSBundle bundleWithPath:path]
                    .infoDictionary[@"CFBundleShortVersionString"];
      if (version) {
        break;
      }
    }
    NSArray<NSString*>* parts =
        [(version ?: @"18.0") componentsSeparatedByString:@"."];
    return [NSString
        stringWithFormat:@"Version/%@.%@ Safari/605.1.15", parts[0],
                         parts.count > 1 ? parts[1] : @"0"];
  }();
  return product;
}

bool IsWeb(NSURL* url) {
  NSString* scheme = url.scheme.lowercaseString;
  return [scheme isEqualToString:@"https"] || [scheme isEqualToString:@"http"];
}

// A store's name: the profile's folder and the Space's partition.
NSUUID* StoreId(content::BrowserContext* context,
                const std::string& partition) {
  const std::string hash =
      base::SHA1HashString(context->GetPath().value() + "|" + partition);
  return [[NSUUID alloc]
      initWithUUIDBytes:reinterpret_cast<const unsigned char*>(hash.data())];
}

WKWebsiteDataStore* StoreFor(content::WebContents* contents) {
  content::BrowserContext* context = contents->GetBrowserContext();
  if (context->IsOffTheRecord()) {
    // One for the private windows, gone with their last page.
    static __weak WKWebsiteDataStore* off_the_record = nil;
    WKWebsiteDataStore* store = off_the_record;
    if (!store) {
      store = [WKWebsiteDataStore nonPersistentDataStore];
      off_the_record = store;
    }
    return store;
  }
  if (@available(macOS 14.0, *)) {
    return [WKWebsiteDataStore
        dataStoreForIdentifier:StoreId(
                                   context,
                                   bro::spaces::PartitionOf(contents))];
  }
  return [WKWebsiteDataStore defaultDataStore];
}

// The page's icon: the largest it names, else the site's usual one.
NSString* const kIconScript =
    @"(() => { const all = [...document.querySelectorAll("
    @"'link[rel~=\"icon\"],link[rel=\"apple-touch-icon\"]')]"
    @".filter(l => l.href.startsWith('https:') && !/\\.svg/.test(l.href));"
    @"const size = l => parseInt(l.sizes?.value) || "
    @"(l.rel.includes('apple') ? 180 : 16);"
    @"all.sort((a, b) => size(b) - size(a));"
    @"return all[0]?.href ?? location.origin + '/favicon.ico'; })()";

// The video that plays goes to Picture-in-Picture, kept by WebKit's world
// apart from the page's.
NSString* const kEnterPipScript =
    @"if (document.pictureInPictureElement) return;"
    @"const area = v => v.videoWidth * v.videoHeight;"
    @"const video = [...document.querySelectorAll('video')]"
    @".filter(v => !v.paused && !v.ended && v.readyState > 2 && area(v))"
    @".sort((a, b) => area(b) - area(a))[0];"
    @"if (!video) return;"
    @"await video.requestPictureInPicture(); self.broPip = video;";
NSString* const kExitPipScript =
    @"const video = self.broPip; delete self.broPip;"
    @"if (video && document.pictureInPictureElement === video)"
    @" await document.exitPictureInPicture();";

// What shows when a page can't be reached: WebKit leaves it blank.
NSString* FailurePage(NSString* reason) {
  return base::SysUTF8ToNSString(base::StrCat(
      {"<!doctype html><meta charset=\"utf-8\"><style>"
       ":root{color-scheme:light dark}body{display:grid;place-content:center;"
       "min-height:90vh;margin:0 24px;text-align:center;"
       "font:13px/1.5 system-ui}h1{font-size:17px;margin:0 0 6px}"
       "p{margin:0;opacity:.65}</style><h1>",
       base::EscapeForHTML(
           base::UTF16ToUTF8(bro::Tr(u"Cette page ne s’ouvre pas"))),
       "</h1><p>", base::EscapeForHTML(base::SysNSStringToUTF8(reason)),
       "</p><p>",
       base::EscapeForHTML(base::UTF16ToUTF8(
           bro::Tr(u"Rechargez-la pour essayer à nouveau."))),
       "</p>"}));
}

}  // namespace

// The web view's container: Views sees and places it alone (WebKit moves the
// web view to a window of its own for full screen). The part of the page the
// floating sidebar covers is cut from it, the page keeping its size.
@interface BroWebKitContainer : NSView
@property(nonatomic, weak) WKWebView* web;
@property(nonatomic) CGFloat coveredLeft;
// In the video's window, the mouse is for Bro's buttons.
@property(nonatomic) BOOL floating;
- (void)place;
@end

@implementation BroWebKitContainer
@synthesize web = _web;
@synthesize coveredLeft = _coveredLeft;
@synthesize floating = _floating;
- (NSView*)hitTest:(NSPoint)point {
  return _floating ? nil : [super hitTest:point];
}
- (void)setFrameSize:(NSSize)size {
  [super setFrameSize:size];
  [self place];
}
- (void)setCoveredLeft:(CGFloat)covered {
  _coveredLeft = covered;
  [self place];
}
- (void)place {
  WKWebView* web = self.web;
  if (web.superview == self) {
    web.frame = NSMakeRect(-_coveredLeft, 0,
                           NSWidth(self.bounds) + _coveredLeft,
                           NSHeight(self.bounds));
  }
}
@end

@interface BroWebKitDelegate : NSObject <WKNavigationDelegate,
                                         WKUIDelegate,
                                         WKScriptMessageHandler,
                                         NSWindowDelegate>
// Null once the page is gone.
@property(nonatomic) WebKitPage* owner;
// The page that could not be reached, while its message shows.
@property(nonatomic, strong) NSURL* unreachable;
// Where the page's player is: nil, the page itself.
@property(nonatomic, readonly) WKFrameInfo* mediaFrame;
@end

@implementation BroWebKitDelegate {
  // The sign-in windows the page opened.
  NSMutableArray<NSWindow*>* _popups;
  WKWebView* __weak _web;
  NSURLSession* _icons;
  int _crashes;
  // The page's last navigation sent a form.
  BOOL _posted;
  NSString* _mediaFrameId;
  NSString* _mediaArtwork;
}

@synthesize owner = _owner;
@synthesize unreachable = _unreachable;
@synthesize mediaFrame = _mediaFrame;

- (instancetype)initWithWebView:(WKWebView*)web owner:(WebKitPage*)owner {
  if ((self = [super init])) {
    _web = web;
    _owner = owner;
    _popups = [NSMutableArray array];
    for (NSString* key in [self keys]) {
      [web addObserver:self forKeyPath:key options:0 context:nil];
    }
  }
  return self;
}

- (NSArray<NSString*>*)keys {
  NSMutableArray* keys = [@[ @"title", @"URL" ] mutableCopy];
  [keys addObject:@"fullscreenState"];
  if ([_web respondsToSelector:NSSelectorFromString(@"_isPlayingAudio")]) {
    [keys addObject:@"_isPlayingAudio"];
  }
  return keys;
}

- (void)close {
  _owner = nullptr;
  WKWebView* web = _web;
  for (NSString* key in [self keys]) {
    [web removeObserver:self forKeyPath:key];
  }
  for (NSWindow* popup in [_popups copy]) {
    [popup close];
  }
  [_icons invalidateAndCancel];
  [web.configuration.userContentController removeAllScriptMessageHandlers];
}

- (void)observeValueForKeyPath:(NSString*)path
                      ofObject:(id)object
                        change:(NSDictionary*)change
                       context:(void*)context {
  if (!_owner) {
    return;
  }
  if ([path isEqualToString:@"title"]) {
    if (_web.title.length) {
      _owner->OnTitle(base::SysNSStringToUTF16(_web.title));
    }
  } else if ([path isEqualToString:@"URL"]) {
    // Within the site (a page that changes its address): a page on its way
    // in only counts once it is there (didCommit).
    if (!_web.loading) {
      [self tellUrl];
    }
  } else if ([path isEqualToString:@"fullscreenState"]) {
    // Back from its full screen window, at the size the card has now.
    NSView* container = _web.superview;
    if (_web.fullscreenState == WKFullscreenStateNotInFullscreen &&
        [container isKindOfClass:[BroWebKitContainer class]]) {
      [static_cast<BroWebKitContainer*>(container) place];
    }
  } else {
    _owner->OnPlayingChanged();
  }
}

- (void)tellUrl {
  if (_owner && IsWeb(_web.URL)) {
    _owner->OnUrl(net::GURLWithNSURL(_web.URL));
  }
}

// WKNavigationDelegate

- (void)webView:(WKWebView*)web
    decidePolicyForNavigationAction:(WKNavigationAction*)action
                    decisionHandler:
                        (void (^)(WKNavigationActionPolicy))decide {
  NSURL* url = action.request.URL;
  // ⌘-click: a tab behind, as in the rest of Bro.
  if (web == _web && action.navigationType == WKNavigationTypeLinkActivated &&
      (action.modifierFlags & NSEventModifierFlagCommand) && IsWeb(url) &&
      _owner) {
    decide(WKNavigationActionPolicyCancel);
    _owner->OpenInTab(net::GURLWithNSURL(url),
                      action.modifierFlags & NSEventModifierFlagShift);
    return;
  }
  // <a download>.
  if (action.shouldPerformDownload && IsWeb(url)) {
    decide(WKNavigationActionPolicyCancel);
    if (_owner) {
      _owner->Download(net::GURLWithNSURL(url));
    }
    return;
  }
  if (web == _web && action.targetFrame.mainFrame) {
    _posted = ![action.request.HTTPMethod ?: @"GET" isEqualToString:@"GET"];
  }
  // The sites' own apps ("spotify:") are not opened from here.
  NSString* scheme = url.scheme.lowercaseString;
  decide(IsWeb(url) ||
                 [@[ @"about", @"blob", @"data" ] containsObject:scheme ?: @""]
             ? WKNavigationActionPolicyAllow
             : WKNavigationActionPolicyCancel);
}

- (void)webView:(WKWebView*)web
    decidePolicyForNavigationResponse:(WKNavigationResponse*)response
                      decisionHandler:
                          (void (^)(WKNavigationResponsePolicy))decide {
  NSURL* url = response.response.URL;
  NSString* disposition = nil;
  if ([response.response isKindOfClass:[NSHTTPURLResponse class]]) {
    disposition = [static_cast<NSHTTPURLResponse*>(response.response)
        valueForHTTPHeaderField:@"Content-Disposition"];
  }
  if (response.canShowMIMEType &&
      ![disposition.lowercaseString hasPrefix:@"attachment"]) {
    decide(WKNavigationResponsePolicyAllow);
    return;
  }
  // A file: WebKit would drop it. A form's answer can't be asked for again.
  decide(WKNavigationResponsePolicyCancel);
  if (web == _web && response.forMainFrame && !_posted && _owner &&
      IsWeb(url)) {
    _owner->Download(net::GURLWithNSURL(url));
  }
}

- (void)webView:(WKWebView*)web
    didFailProvisionalNavigation:(WKNavigation*)navigation
                       withError:(NSError*)error {
  // Not one that was stopped, or that became a download.
  if (web != _web || ![error.domain isEqualToString:NSURLErrorDomain] ||
      error.code == NSURLErrorCancelled) {
    return;
  }
  NSURL* url = error.userInfo[NSURLErrorFailingURLErrorKey];
  if (!IsWeb(url)) {
    return;
  }
  self.unreachable = url;
  [web loadHTMLString:FailurePage(error.localizedDescription) baseURL:nil];
}

- (void)webView:(WKWebView*)web didCommitNavigation:(WKNavigation*)navigation {
  if (web == _web) {
    if (IsWeb(web.URL)) {
      self.unreachable = nil;
    }
    _mediaFrame = nil;
    _mediaFrameId = nil;
    _mediaArtwork = nil;
    if (_owner) {
      _owner->OnPageLeft();
    }
    [self tellUrl];
  } else {
    // A sign-in window says where it is.
    web.window.title = web.URL.host ?: @"";
  }
}

- (void)webView:(WKWebView*)web didFinishNavigation:(WKNavigation*)navigation {
  if (web != _web) {
    return;
  }
  [self tellUrl];
  if (!IsWeb(web.URL)) {
    return;  // FailurePage().
  }
  __weak BroWebKitDelegate* weak = self;
  [web evaluateJavaScript:kIconScript
                  inFrame:nil
           inContentWorld:WKContentWorld.defaultClientWorld
        completionHandler:^(id result, NSError* error) {
          if ([result isKindOfClass:[NSString class]]) {
            [weak fetchIcon:[NSURL URLWithString:result]];
          }
        }];
}

- (void)fetchIcon:(NSURL*)url {
  if (!_owner || ![url.scheme isEqualToString:@"https"]) {
    return;
  }
  __weak BroWebKitDelegate* weak = self;
  [self fetch:url
         then:^(NSImage* image) {
           [weak showIcon:image from:url];
         }];
}

- (void)fetch:(NSURL*)url then:(void (^)(NSImage*))done {
  if (!_icons) {
    _icons = [NSURLSession
        sessionWithConfiguration:[NSURLSessionConfiguration
                                     ephemeralSessionConfiguration]];
  }
  [[_icons dataTaskWithURL:url
         completionHandler:^(NSData* data, NSURLResponse* response,
                             NSError* error) {
           const BOOL refused =
               [response isKindOfClass:[NSHTTPURLResponse class]] &&
               ((NSHTTPURLResponse*)response).statusCode != 200;
           if (!data || refused || data.length > 4 * 1024 * 1024) {
             return;
           }
           dispatch_async(dispatch_get_main_queue(), ^{
             done([[NSImage alloc] initWithData:data]);
           });
         }] resume];
}

// WKScriptMessageHandler: the page's player (webkit_media_script.h).
- (void)userContentController:(WKUserContentController*)controller
      didReceiveScriptMessage:(WKScriptMessage*)message {
  // Not a sign-in window's, which shares the page's scripts.
  if (!_owner || message.webView != _web ||
      ![message.body isKindOfClass:[NSDictionary class]]) {
    return;
  }
  NSDictionary* body = message.body;
  NSNumber* (^number)(NSString*) = ^NSNumber*(NSString* key) {
    return [body[key] isKindOfClass:[NSNumber class]] ? body[key] : nil;
  };
  NSString* (^text)(NSString*) = ^NSString*(NSString* key) {
    return [body[key] isKindOfClass:[NSString class]] ? body[key] : @"";
  };
  NSString* frame = text(@"frame");
  const bool playing = number(@"playing").boolValue;
  // Of several frames, the one that was heard last.
  if (_mediaFrameId && ![frame isEqualToString:_mediaFrameId] &&
      (!playing || number(@"muted").boolValue)) {
    return;
  }
  const bool present = number(@"playing") != nil;
  _mediaFrameId = present ? frame : nil;
  _mediaFrame = message.frameInfo;

  const auto seconds = [](NSNumber* value) {
    return base::Seconds(std::clamp(value.doubleValue, 0., 1e7));
  };
  const auto line = [](NSString* value) {
    return base::SysNSStringToUTF16(
        [value substringToIndex:std::min<NSUInteger>(value.length, 300)]);
  };
  WebKitPage::Media media;
  media.present = present;
  media.playing = playing;
  media.muted = number(@"muted").boolValue;
  media.ended = number(@"ended").boolValue;
  media.has_next = number(@"next").boolValue;
  media.title = line(text(@"title"));
  media.artist = line(text(@"artist"));
  media.duration = seconds(number(@"duration"));
  media.position = seconds(number(@"time"));
  media.at = base::TimeTicks::Now();
  media.rate = number(@"rate") ? number(@"rate").doubleValue : 1;
  media.video = gfx::Size(std::clamp(number(@"width").intValue, 0, 16384),
                          std::clamp(number(@"height").intValue, 0, 16384));
  media.main_frame = message.frameInfo.mainFrame;
  _owner->OnMedia(std::move(media));

  NSString* artwork = text(@"artwork");
  if (!_owner || [artwork isEqualToString:_mediaArtwork ?: @""]) {
    return;
  }
  _mediaArtwork = artwork;
  NSURL* url = artwork.length ? [NSURL URLWithString:artwork] : nil;
  if (!url) {
    _owner->OnMediaArtwork(gfx::Image());
    return;
  }
  __weak BroWebKitDelegate* weak = self;
  [self fetch:url
         then:^(NSImage* image) {
           [weak showArtwork:image from:artwork];
         }];
}

- (void)showArtwork:(NSImage*)image from:(NSString*)address {
  if (!_owner || ![address isEqualToString:_mediaArtwork] || !image.valid ||
      image.size.width < 1 || image.size.height < 1) {
    return;
  }
  const CGFloat scale =
      std::min(1., 136 / std::min(image.size.width, image.size.height));
  NSImage* small =
      [NSImage imageWithSize:NSMakeSize(std::ceil(image.size.width * scale),
                                        std::ceil(image.size.height * scale))
                     flipped:NO
              drawingHandler:^BOOL(NSRect rect) {
                [NSGraphicsContext currentContext].imageInterpolation =
                    NSImageInterpolationHigh;
                [image drawInRect:rect];
                return YES;
              }];
  _owner->OnMediaArtwork(gfx::Image(small));
}

- (void)showIcon:(NSImage*)image from:(NSURL*)url {
  if (!_owner || !image.valid || image.size.width < 1) {
    return;
  }
  NSImage* small =
      [NSImage imageWithSize:NSMakeSize(16, 16)
                     flipped:NO
              drawingHandler:^BOOL(NSRect rect) {
                [NSGraphicsContext currentContext].imageInterpolation =
                    NSImageInterpolationHigh;
                [image drawInRect:rect];
                return YES;
              }];
  _owner->OnIcon(net::GURLWithNSURL(url), gfx::Image(small));
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView*)web {
  // Once or twice; a page that always ends so stays blank.
  if (web == _web && ++_crashes <= 2) {
    [web reload];
  }
}

// WKUIDelegate

- (WKWebView*)webView:(WKWebView*)web
    createWebViewWithConfiguration:(WKWebViewConfiguration*)configuration
               forNavigationAction:(WKNavigationAction*)action
                    windowFeatures:(WKWindowFeatures*)features {
  if (!_owner) {
    return nil;
  }
  // A link to a new page is a tab; a window with a size (signing in with
  // Google or Apple) is one, which must talk to the page that opened it. So
  // is a sign-in page opened without a size.
  if (!features.width && !features.height && IsWeb(action.request.URL) &&
      !bro::webkit::IsSharedSignIn(
          net::GURLWithNSURL(action.request.URL))) {
    _owner->OpenInTab(net::GURLWithNSURL(action.request.URL), true);
    return nil;
  }
  const CGFloat width = std::clamp(features.width.doubleValue, 420., 1000.);
  const CGFloat height = std::clamp(features.height.doubleValue, 520., 900.);
  NSWindow* window = [[NSWindow alloc]
      initWithContentRect:NSMakeRect(0, 0, width, height)
                styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                          NSWindowStyleMaskResizable
                  backing:NSBackingStoreBuffered
                    defer:NO];
  window.releasedWhenClosed = NO;
  window.delegate = self;
  WKWebView* popup =
      [[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, width, height)
                         configuration:configuration];
  popup.navigationDelegate = self;
  popup.UIDelegate = self;
  window.contentView = popup;
  window.title = action.request.URL.host ?: @"";
  if (NSWindow* over = web.window) {
    // Over the browser's window, on its screen.
    const NSRect frame = over.frame;
    [window setFrameOrigin:NSMakePoint(
                               NSMidX(frame) - NSWidth(window.frame) / 2,
                               NSMidY(frame) - NSHeight(window.frame) / 2)];
  } else {
    [window center];
  }
  [_popups addObject:window];
  [window makeKeyAndOrderFront:nil];
  return popup;
}

- (void)webViewDidClose:(WKWebView*)web {
  if (web != _web) {
    [web.window close];
  }
}

- (void)windowWillClose:(NSNotification*)notification {
  [_popups removeObject:notification.object];
}

- (void)webView:(WKWebView*)web
    runOpenPanelWithParameters:(WKOpenPanelParameters*)parameters
              initiatedByFrame:(WKFrameInfo*)frame
             completionHandler:(void (^)(NSArray<NSURL*>*))done {
  if (!web.window) {
    done(nil);
    return;
  }
  NSOpenPanel* panel = [NSOpenPanel openPanel];
  panel.allowsMultipleSelection = parameters.allowsMultipleSelection;
  panel.canChooseDirectories = parameters.allowsDirectories;
  [panel beginSheetModalForWindow:web.window
                completionHandler:^(NSModalResponse response) {
                  done(response == NSModalResponseOK ? panel.URLs : nil);
                }];
}

- (void)webView:(WKWebView*)web
    runJavaScriptAlertPanelWithMessage:(NSString*)message
                      initiatedByFrame:(WKFrameInfo*)frame
                     completionHandler:(void (^)(void))done {
  [self ask:message
       frame:frame
      window:web.window
      cancel:NO
        done:^(BOOL accepted) {
          done();
        }];
}

- (void)webView:(WKWebView*)web
    runJavaScriptConfirmPanelWithMessage:(NSString*)message
                        initiatedByFrame:(WKFrameInfo*)frame
                       completionHandler:(void (^)(BOOL))done {
  [self ask:message frame:frame window:web.window cancel:YES done:done];
}

- (void)ask:(NSString*)message
      frame:(WKFrameInfo*)frame
     window:(NSWindow*)window
     cancel:(BOOL)cancel
       done:(void (^)(BOOL))done {
  // Behind another tab: no.
  if (!window) {
    done(NO);
    return;
  }
  NSAlert* alert = [[NSAlert alloc] init];
  alert.messageText = frame.securityOrigin.host ?: @"";
  alert.informativeText = message ?: @"";
  [alert addButtonWithTitle:@"OK"];
  if (cancel) {
    [alert addButtonWithTitle:base::SysUTF16ToNSString(bro::Tr(u"Annuler"))];
  }
  [alert beginSheetModalForWindow:window
                completionHandler:^(NSModalResponse response) {
                  done(response == NSAlertFirstButtonReturn);
                }];
}

@end

namespace bro::webkit {

struct WebKitPage::Views {
  BroWebKitContainer* __strong container = nil;
  WKWebView* __strong web = nil;
  BroWebKitDelegate* __strong delegate = nil;
  // The tab's zoom; and the page's size there, in points, while it floats.
  double zoom = 1;
  CGFloat width = 0;
};

namespace {

base::RepeatingClosureList& Changed() {
  static base::NoDestructor<base::RepeatingClosureList> changed;
  return *changed;
}

WebKitPage::IconStore& Icons() {
  static base::NoDestructor<WebKitPage::IconStore> icons;
  return *icons;
}

// `broMedia`.`name`(`value`), where the page's player is.
void RunMedia(WKWebView* web,
              WKFrameInfo* frame,
              NSString* name,
              id value = nil) {
  [web callAsyncJavaScript:@"return self.broMedia?.run(name, value)"
                 arguments:@{@"name" : name, @"value" : value ?: NSNull.null}
                   inFrame:frame
            inContentWorld:WKContentWorld.defaultClientWorld
         completionHandler:nil];
}

// `selector` of WebKit's own, if this macOS has it.
void SetMuted(WKWebView* web, bool muted) {
  SEL selector = NSSelectorFromString(@"_setPageMuted:");
  if ([web respondsToSelector:selector]) {
    using SetPageMuted = void (*)(id, SEL, NSUInteger);
    reinterpret_cast<SetPageMuted>([web methodForSelector:selector])(
        web, selector, muted ? 1 : 0);
  }
}

// Development: with Chromium's own switch for that, the page goes on drawing
// when its window is covered or the screen locked.
void DrawWhenCovered(WKWebView* web) {
  SEL selector = NSSelectorFromString(@"_setWindowOcclusionDetectionEnabled:");
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          "disable-backgrounding-occluded-windows") &&
      [web respondsToSelector:selector]) {
    using SetEnabled = void (*)(id, SEL, BOOL);
    reinterpret_cast<SetEnabled>([web methodForSelector:selector])(
        web, selector, NO);
  }
}

}  // namespace

WEB_CONTENTS_USER_DATA_KEY_IMPL(WebKitPage);

// static
void WebKitPage::Prepare(content::WebContents* contents, const GURL& url) {
  CreateForWebContents(contents);
  FromWebContents(contents)->expected_ = url;
}

WebKitPage::WebKitPage(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<WebKitPage>(*contents) {}

WebKitPage::~WebKitPage() {
  shown_ = false;
  // Out of its window first: Views holds the view without owning it.
  on_gone_.Notify();
  if (views_) {
    [views_->delegate close];
    views_->web.navigationDelegate = nil;
    views_->web.UIDelegate = nil;
    [views_->web stopLoading];
    [views_->web removeFromSuperview];
  }
}

gfx::NativeView WebKitPage::view() const {
  return views_ ? gfx::NativeView(views_->container) : gfx::NativeView();
}

void WebKitPage::Fit(const gfx::RoundedCornersF& radii, int covered_left) {
  if (!views_) {
    return;
  }
  // The layer's y axis goes up: its top corners are the MaxY ones.
  CACornerMask corners = 0;
  if (radii.upper_left() > 0 && !covered_left) {
    corners |= kCALayerMinXMaxYCorner;
  }
  if (radii.upper_right() > 0) {
    corners |= kCALayerMaxXMaxYCorner;
  }
  if (radii.lower_left() > 0 && !covered_left) {
    corners |= kCALayerMinXMinYCorner;
  }
  if (radii.lower_right() > 0) {
    corners |= kCALayerMaxXMinYCorner;
  }
  views_->container.layer.maskedCorners = corners;
  views_->container.layer.cornerRadius =
      std::max({radii.upper_left(), radii.upper_right(), radii.lower_left(),
                radii.lower_right()});
  views_->container.coveredLeft = covered_left;
}

void WebKitPage::Focus() {
  if (views_) {
    [views_->web.window makeFirstResponder:views_->web];
  }
}

void WebKitPage::Reload() {
  if (!views_) {
    return;
  }
  if (NSURL* unreachable = views_->delegate.unreachable) {
    [views_->web loadRequest:[NSURLRequest requestWithURL:unreachable]];
  } else {
    [views_->web reload];
  }
}

bool WebKitPage::GoToOffset(int offset) {
  WKBackForwardListItem* item =
      views_ && offset
          ? [views_->web.backForwardList itemAtIndex:offset]
          : nil;
  if (!item) {
    return false;
  }
  [views_->web goToBackForwardListItem:item];
  return true;
}

bool WebKitPage::CanGoToOffset(int offset) const {
  return views_ && offset &&
         [views_->web.backForwardList itemAtIndex:offset] != nil;
}

bool WebKitPage::IsPlaying() const {
  if (!views_ ||
      ![views_->web
          respondsToSelector:NSSelectorFromString(@"_isPlayingAudio")]) {
    return false;
  }
  return [[views_->web valueForKey:@"_isPlayingAudio"] boolValue];
}

void WebKitPage::EnterPictureInPicture() {
  // Its full screen already shows over everything.
  if (views_ &&
      views_->web.fullscreenState == WKFullscreenStateNotInFullscreen) {
    [views_->web callAsyncJavaScript:kEnterPipScript
                           arguments:nil
                             inFrame:nil
                      inContentWorld:WKContentWorld.defaultClientWorld
                   completionHandler:nil];
  }
}

void WebKitPage::ExitPictureInPicture() {
  if (views_) {
    [views_->web callAsyncJavaScript:kExitPipScript
                           arguments:nil
                             inFrame:nil
                      inContentWorld:WKContentWorld.defaultClientWorld
                   completionHandler:nil];
  }
}

bool WebKitPage::IsSecure() const {
  return views_ && !views_->delegate.unreachable &&
         views_->web.hasOnlySecureContent;
}

void WebKitPage::OnTitle(const std::u16string& title) {
  if (shown_) {
    web_contents()->UpdateTitleForEntry(
        web_contents()->GetController().GetLastCommittedEntry(), title);
  }
}

void WebKitPage::OnUrl(const GURL& url) {
  content::NavigationEntry* entry =
      web_contents()->GetController().GetLastCommittedEntry();
  if (shown_ && entry && entry->GetVirtualURL() != url) {
    entry->SetVirtualURL(url);
    web_contents()->NotifyNavigationStateChanged(
        content::INVALIDATE_TYPE_URL);
  }
}

void WebKitPage::OnIcon(const GURL& icon_url, const gfx::Image& icon) {
  content::NavigationEntry* entry =
      web_contents()->GetController().GetLastCommittedEntry();
  if (!shown_ || !entry) {
    return;
  }
  content::FaviconStatus& status = entry->GetFavicon();
  status.valid = true;
  status.url = icon_url;
  status.image = icon;
  web_contents()->NotifyNavigationStateChanged(content::INVALIDATE_TYPE_TAB);
  if (Icons()) {
    Icons().Run(web_contents(), icon_url, icon);
  }
}

void WebKitPage::OnPlayingChanged() {
  web_contents()->NotifyNavigationStateChanged(content::INVALIDATE_TYPE_AUDIO);
  if (views_ && !media_.present && IsPlaying()) {
    [views_->web evaluateJavaScript:@"self.broMedia?.scan()"
                            inFrame:nil
                     inContentWorld:WKContentWorld.defaultClientWorld
                  completionHandler:nil];
  }
  Changed().Notify();
}

void WebKitPage::OnMedia(Media media) {
  media_ = std::move(media);
  on_media_.Notify();
}

void WebKitPage::OnMediaArtwork(const gfx::Image& artwork) {
  media_artwork_ = artwork.AsImageSkia();
  on_media_.Notify();
}

void WebKitPage::OnPageLeft() {
  // Another page is there, whole: not for the video's window.
  FloatVideo(false);
  media_artwork_ = gfx::ImageSkia();
  OnMedia(Media());
}

base::CallbackListSubscription WebKitPage::RegisterOnMedia(
    base::RepeatingClosure callback) {
  return on_media_.Add(std::move(callback));
}

void WebKitPage::PlayMedia(bool play) {
  if (views_) {
    RunMedia(views_->web, views_->delegate.mediaFrame,
             play ? @"play" : @"pause");
  }
}

void WebKitPage::NextMedia() {
  if (views_) {
    RunMedia(views_->web, views_->delegate.mediaFrame, @"next");
  }
}

void WebKitPage::MuteMedia(bool mute) {
  if (views_) {
    RunMedia(views_->web, views_->delegate.mediaFrame, @"mute", @(mute));
  }
}

void WebKitPage::SeekMedia(base::TimeDelta position) {
  if (views_) {
    RunMedia(views_->web, views_->delegate.mediaFrame, @"seek",
             @(position.InSecondsF()));
  }
}

void WebKitPage::ShowMediaFullscreen() {
  if (views_) {
    RunMedia(views_->web, views_->delegate.mediaFrame, @"fullscreen");
  }
}

bool WebKitPage::CanFloatVideo() const {
  return views_ && shown_ && media_.playing && media_.main_frame &&
         !media_.video.IsEmpty() &&
         views_->web.fullscreenState == WKFullscreenStateNotInFullscreen;
}

void WebKitPage::FloatVideo(bool floating) {
  if (!views_ || floating == floating_) {
    return;
  }
  floating_ = floating;
  floats_by_hand_ = false;
  if (floating) {
    views_->width = std::max(NSWidth(views_->web.frame), 1.);
    views_->container.coveredLeft = 0;
  }
  [views_->web callAsyncJavaScript:@"self.broMedia?.pip(on)"
                         arguments:@{
                           @"on" : @(floating)
                         }
                           inFrame:nil
                    inContentWorld:WKContentWorld.defaultClientWorld
                 completionHandler:nil];
  if (!floating) {
    [views_->container removeFromSuperview];
    views_->container.autoresizingMask = NSViewNotSizable;
    views_->container.hidden = NO;
    views_->web.pageZoom = views_->zoom;
  }
  views_->container.floating = floating;
  // WebKitHosts lets go of it, or takes it back.
  Changed().Notify();
}

void WebKitPage::SetFloatsByHand() {
  floats_by_hand_ = floating_;
  Changed().Notify();
}

void WebKitPage::PlaceVideo(gfx::NativeView window,
                            const gfx::Rect& bounds,
                            int radius,
                            bool visible) {
  NSView* parent = window.GetNativeNSView();
  if (!views_ || !floating_ || !parent) {
    return;
  }
  BroWebKitContainer* container = views_->container;
  if (container.superview != parent ||
      parent.subviews.firstObject != container) {
    [parent addSubview:container positioned:NSWindowBelow relativeTo:nil];
  }
  // The window's content may be resized after this: from its top.
  container.autoresizingMask = NSViewMinYMargin;
  container.hidden = !visible;
  if (!visible || bounds.IsEmpty()) {
    return;
  }
  container.layer.maskedCorners =
      kCALayerMinXMinYCorner | kCALayerMaxXMinYCorner | kCALayerMinXMaxYCorner |
      kCALayerMaxXMaxYCorner;
  container.layer.cornerRadius = radius;
  NSRect frame = NSRectFromCGRect(bounds.ToCGRect());
  if (!parent.flipped) {
    frame.origin.y = NSHeight(parent.bounds) - NSMaxY(frame);
  }
  container.frame = frame;
  // Smaller, but as wide for the page as it was: its layout stays the same.
  views_->web.pageZoom = views_->zoom * bounds.width() / views_->width;
}

void WebKitPage::OpenInTab(const GURL& url, bool foreground) {
  web_contents()->OpenURL(
      content::OpenURLParams(
          url, content::Referrer(),
          foreground ? ui::mojom::WindowOpenDisposition::kNewForegroundTab
                     : ui::mojom::WindowOpenDisposition::kNewBackgroundTab,
          ui::PAGE_TRANSITION_LINK, /*is_renderer_initiated=*/false),
      /*navigation_handle_callback=*/{});
}

void WebKitPage::Download(const GURL& url) {
  constexpr net::NetworkTrafficAnnotationTag kAnnotation =
      net::DefineNetworkTrafficAnnotation("bro_webkit_page_download", R"(
        semantics {
          sender: "Bro's pages shown by macOS's engine"
          description: "Downloads the file that such a page links to."
          trigger: "The user follows a link to a file."
          data: "The file's address."
          destination: WEBSITE
        }
        policy {
          cookies_allowed: YES
          cookies_store: "user"
          setting: "None: the user asks for each."
          policy_exception_justification: "Not implemented."
        })");
  auto download =
      content::DownloadRequestUtils::CreateDownloadForWebContentsMainFrame(
          web_contents(), url, kAnnotation);
  // Chromium asks before several in a row.
  download->set_content_initiated(true);
  web_contents()->GetBrowserContext()->GetDownloadManager()->DownloadUrl(
      std::move(download));
}

base::CallbackListSubscription WebKitPage::RegisterOnGone(
    base::OnceClosure callback) {
  return on_gone_.Add(std::move(callback));
}

// static
base::CallbackListSubscription WebKitPage::RegisterOnChanged(
    base::RepeatingClosure callback) {
  return Changed().Add(std::move(callback));
}

// static
void WebKitPage::SetIconStore(IconStore store) {
  Icons() = std::move(store);
}

void WebKitPage::DidFinishNavigation(content::NavigationHandle* handle) {
  if (!handle->IsInPrimaryMainFrame() || !handle->HasCommitted() ||
      handle->IsSameDocument()) {
    return;
  }
  if (expected_ && handle->IsErrorPage() && handle->GetURL() == *expected_) {
    const GURL url = *std::exchange(expected_, std::nullopt);
    Load(url);
    return;
  }
  // The tab went elsewhere.
  Close();
}

void WebKitPage::DidUpdateAudioMutingState(bool muted) {
  if (views_) {
    SetMuted(views_->web, muted);
  }
}

void WebKitPage::WasDiscarded() {
  Close();
}

void WebKitPage::OnZoomControllerDestroyed(zoom::ZoomController* controller) {
  zoom_.Reset();
}

void WebKitPage::OnZoomChanged(
    const zoom::ZoomController::ZoomChangedEventData& data) {
  if (views_) {
    views_->zoom = blink::ZoomLevelToZoomFactor(data.new_zoom_level);
    if (!floating_) {
      views_->web.pageZoom = views_->zoom;
    }
  }
}

void WebKitPage::Load(const GURL& url) {
  if (!views_) {
    WKWebViewConfiguration* configuration =
        [[WKWebViewConfiguration alloc] init];
    configuration.websiteDataStore = StoreFor(web_contents());
    configuration.applicationNameForUserAgent = SafariProduct();
    configuration.preferences.elementFullscreenEnabled = YES;
    if ([configuration.preferences
            respondsToSelector:NSSelectorFromString(
                                   @"_setAllowsPictureInPictureMediaPlayback"
                                   @":")]) {
      [configuration.preferences setValue:@YES
                                   forKey:@"allowsPictureInPictureMediaPlay"
                                          @"back"];
    }
    // Behind another tab, WebKit stops a page that has been silent for a
    // moment: slowed down only, a playlist goes on to its next song.
    if (@available(macOS 14.0, *)) {
      configuration.preferences.inactiveSchedulingPolicy =
          WKInactiveSchedulingPolicyThrottle;
    }
    views_ = std::make_unique<Views>();
    views_->container =
        [[BroWebKitContainer alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)];
    views_->container.wantsLayer = YES;
    views_->container.layer.masksToBounds = YES;
    views_->web = [[WKWebView alloc] initWithFrame:views_->container.bounds
                                     configuration:configuration];
    views_->web.allowsBackForwardNavigationGestures = YES;
    views_->web.allowsMagnification = YES;
    views_->container.web = views_->web;
    [views_->container addSubview:views_->web];
    views_->delegate = [[BroWebKitDelegate alloc] initWithWebView:views_->web
                                                            owner:this];
    WKUserContentController* scripts =
        views_->web.configuration.userContentController;
    const auto add = [&](const char* source, WKContentWorld* world) {
      [scripts addUserScript:
                   [[WKUserScript alloc]
                         initWithSource:base::SysUTF8ToNSString(source)
                          injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                       forMainFrameOnly:NO
                         inContentWorld:world]];
    };
    add(kMediaPageScript, WKContentWorld.pageWorld);
    add(kMediaScript, WKContentWorld.defaultClientWorld);
    [scripts addScriptMessageHandler:views_->delegate
                        contentWorld:WKContentWorld.defaultClientWorld
                                name:@"broMedia"];
    DrawWhenCovered(views_->web);
    views_->web.navigationDelegate = views_->delegate;
    views_->web.UIDelegate = views_->delegate;
    SetMuted(views_->web, web_contents()->IsAudioMuted());
    // "Agrandir la page" acts on the tab's empty page: the same for this one.
    if (auto* zoom = zoom::ZoomController::FromWebContents(web_contents())) {
      zoom_.Observe(zoom);
      views_->zoom = blink::ZoomLevelToZoomFactor(zoom->GetZoomLevel());
      views_->web.pageZoom = views_->zoom;
    }
  }
  shown_ = true;
  if (NSURL* address = net::NSURLWithGURL(url)) {
    [views_->web loadRequest:[NSURLRequest requestWithURL:address]];
  }
  Changed().Notify();
}

void WebKitPage::Close() {
  if (shown_) {
    shown_ = false;
    Changed().Notify();
    OnPageLeft();
  }
  // Not while the tab tells its observers.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<WebKitPage> self) {
                       if (self && !self->shown_ && !self->expected_) {
                         self->web_contents()->RemoveUserData(UserDataKey());
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

void ForgetWebKitSite(content::BrowserContext* context,
                      const std::vector<std::string>& partitions,
                      const std::string& domain) {
  if (domain.empty() || context->IsOffTheRecord()) {
    return;
  }
  NSString* name = base::SysUTF8ToNSString(domain);
  void (^forget)(WKWebsiteDataStore*) = ^(WKWebsiteDataStore* store) {
    NSSet* types = [WKWebsiteDataStore allWebsiteDataTypes];
    [store fetchDataRecordsOfTypes:types
                 completionHandler:^(NSArray<WKWebsiteDataRecord*>* records) {
                   NSMutableArray* found = [NSMutableArray array];
                   for (WKWebsiteDataRecord* record in records) {
                     if ([record.displayName isEqualToString:name] ||
                         [record.displayName
                             hasSuffix:[@"." stringByAppendingString:name]]) {
                       [found addObject:record];
                     }
                   }
                   if (found.count) {
                     [store removeDataOfTypes:types
                               forDataRecords:found
                            completionHandler:^{
                            }];
                   }
                 }];
  };
  if (@available(macOS 14.0, *)) {
    NSMutableSet<NSUUID*>* ids =
        [NSMutableSet setWithObject:StoreId(context, std::string())];
    for (const std::string& partition : partitions) {
      [ids addObject:StoreId(context, partition)];
    }
    // Only the stores there are: asking for one would make it.
    [WKWebsiteDataStore
        fetchAllDataStoreIdentifiers:^(NSArray<NSUUID*>* existing) {
          for (NSUUID* identifier in existing) {
            if ([ids containsObject:identifier]) {
              forget([WKWebsiteDataStore dataStoreForIdentifier:identifier]);
            }
          }
        }];
  } else {
    forget([WKWebsiteDataStore defaultDataStore]);
  }
}

}  // namespace bro::webkit
