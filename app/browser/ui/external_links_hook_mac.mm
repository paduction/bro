#include "bro/browser/ui/external_links_hook.h"

#import <AppKit/AppKit.h>
#import <CoreServices/CoreServices.h>

#include "base/strings/sys_string_conversions.h"

namespace bro {

ExternalLinkSource CurrentExternalLinkSource() {
  NSAppleEventDescriptor* event =
      NSAppleEventManager.sharedAppleEventManager.currentAppleEvent;
  const pid_t pid =
      [event attributeDescriptorForKeyword:keySenderPIDAttr].int32Value;
  if (pid <= 0) {
    return {};
  }
  NSRunningApplication* app =
      [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
  if (!app || [app isEqual:NSRunningApplication.currentApplication]) {
    return {};
  }
  return {base::SysNSStringToUTF8(app.bundleIdentifier ?: @""),
          base::SysNSStringToUTF8(app.localizedName ?: @"")};
}

}  // namespace bro
