#include "bro/browser/ui/app_icon.h"

#import <AppKit/AppKit.h>

#include <algorithm>

#include "base/apple/bundle_locations.h"
#include "base/command_line.h"
#include "base/no_destructor.h"
#include "base/strings/sys_string_conversions.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "chrome/common/chrome_switches.h"
#include "components/prefs/pref_service.h"
#include "ui/gfx/image/image_skia_util_mac.h"

namespace bro {

namespace {

// Read by the Dock's plug-in (app/dock_tile/BroDockTile.m).
NSString* const kDefaultsKey = @"BroDockIcon";
NSString* const kChanged = @"app.bro.Bro.DockIconChanged";

constexpr AppIcon kIcons[] = {
    {"", u"Classique"},
    {"nuit", u"Nuit"},
    {"bleu", u"Bleu"},
    {"aurore", u"Aurore"},
    {"encre", u"Encre"},
    {"papier", u"Papier"},
    {"couchant", u"Couchant"},
    {"contour", u"Contour"},
    {"plan", u"Plan"},
    {"verre", u"Verre", /*invite=*/true},
    {"retro", u"Rétro", /*invite=*/true},
    {"pixel", u"Pixel", /*invite=*/true},
};

// nil for the classic icon, or one this version doesn't have.
NSImage* CustomIcon(std::string_view id) {
  if (id.empty() || !std::ranges::contains(kIcons, id, &AppIcon::id)) {
    return nil;
  }
  NSURL* plugin = [base::apple::OuterBundle().builtInPlugInsURL
      URLByAppendingPathComponent:@"BroDockTile.plugin"];
  NSURL* url = [[NSBundle bundleWithURL:plugin]
      URLForResource:base::SysUTF8ToNSString(id)
       withExtension:@"png"];
  return url ? [[NSImage alloc] initWithContentsOfURL:url] : nil;
}

}  // namespace

base::span<const AppIcon> AppIcons() {
  return kIcons;
}

gfx::ImageSkia AppIconImage(std::string_view id, int size) {
  NSImage* icon = CustomIcon(id);
  if (!icon) {
    // The app's own, as Finder shows it: not the one chosen.
    icon = [NSWorkspace.sharedWorkspace
        iconForFile:base::apple::OuterBundle().bundlePath];
  }
  icon = [icon copy];
  icon.size = NSMakeSize(size, size);
  // Drawn at 2x, whatever the sizes of its representations.
  NSBitmapImageRep* rep = [[NSBitmapImageRep alloc]
      initWithBitmapDataPlanes:nullptr
                    pixelsWide:size * 2
                    pixelsHigh:size * 2
                 bitsPerSample:8
               samplesPerPixel:4
                      hasAlpha:YES
                      isPlanar:NO
                colorSpaceName:NSDeviceRGBColorSpace
                   bytesPerRow:0
                  bitsPerPixel:0];
  rep.size = NSMakeSize(size, size);
  NSGraphicsContext* context =
      [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
  context.imageInterpolation = NSImageInterpolationHigh;
  [NSGraphicsContext saveGraphicsState];
  NSGraphicsContext.currentContext = context;
  [icon drawInRect:NSMakeRect(0, 0, size, size)
          fromRect:NSZeroRect
         operation:NSCompositingOperationSourceOver
          fraction:1];
  [NSGraphicsContext restoreGraphicsState];
  NSImage* drawn = [[NSImage alloc] initWithSize:NSMakeSize(size, size)];
  [drawn addRepresentation:rep];
  return gfx::ImageSkiaFromNSImage(drawn);
}

std::string ChosenAppIcon(const PrefService* prefs) {
  const std::string& id = prefs->GetString(spaces::kAppIconPref);
  return std::ranges::contains(kIcons, id, &AppIcon::id) ? id : std::string();
}

void SetAppIcon(PrefService* prefs, std::string_view id) {
  prefs->SetString(spaces::kAppIconPref, id);
  ApplyAppIcon(prefs);
}

void ApplyAppIcon(const PrefService* prefs) {
  const std::string id = ChosenAppIcon(prefs);
  static base::NoDestructor<std::string> applied;
  if (id != *applied) {
    *applied = id;
    // nil: the app's own icon again.
    NSApp.applicationIconImage = CustomIcon(id);
    // Redraws the tile's view, if a download's badge put one (dock_icon.mm).
    [NSApp.dockTile display];
  }

  // The Dock's plug-in. Not from another profile folder (a test's): the one
  // Dock icon is the real Bro's.
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          switches::kUserDataDir)) {
    return;
  }
  NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
  NSString* chosen = id.empty() ? nil : base::SysUTF8ToNSString(id);
  NSString* known = [defaults stringForKey:kDefaultsKey];
  if (chosen == known || [chosen isEqualToString:known]) {
    return;
  }
  if (chosen) {
    [defaults setObject:chosen forKey:kDefaultsKey];
  } else {
    [defaults removeObjectForKey:kDefaultsKey];
  }
  [defaults synchronize];
  [NSDistributedNotificationCenter.defaultCenter
      postNotificationName:kChanged
                    object:nil
                  userInfo:nil
        deliverImmediately:YES];
}

}  // namespace bro
