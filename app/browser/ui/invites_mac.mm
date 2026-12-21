#include "bro/browser/ui/invites_mac.h"

#import <Foundation/Foundation.h>

#include <string>
#include <vector>

#include "base/apple/foundation_util.h"
#include "base/process/launch.h"
#include "base/strings/sys_string_conversions.h"
#include "bro/browser/ui/invite_code.h"

namespace bro {

std::string CodeOfOpenDiskImage() {
  std::string output;
  if (!base::GetAppOutput(
          std::vector<std::string>{"/usr/bin/hdiutil", "info", "-plist"},
          &output)) {
    return std::string();
  }
  NSDictionary* info =
      base::apple::ObjCCast<NSDictionary>([NSPropertyListSerialization
          propertyListWithData:[NSData dataWithBytes:output.data()
                                              length:output.size()]
                       options:NSPropertyListImmutable
                        format:nil
                         error:nil]);
  for (id image in base::apple::ObjCCast<NSArray>(info[@"images"])) {
    NSString* path = base::apple::ObjCCast<NSString>(
        base::apple::ObjCCast<NSDictionary>(image)[@"image-path"]);
    const std::string code = invites::CodeInFileName(
        base::SysNSStringToUTF8(path.lastPathComponent));
    if (!code.empty()) {
      return code;
    }
  }
  return std::string();
}

}  // namespace bro
