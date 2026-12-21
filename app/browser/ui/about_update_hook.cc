#include "bro/browser/ui/about_update_hook.h"

#include <CoreFoundation/CoreFoundation.h>

#include <utility>

#include "base/apple/foundation_util.h"
#include "base/no_destructor.h"
#include "base/strings/sys_string_conversions.h"

namespace bro {

namespace {

AboutUpdateHandler& Handler() {
  static base::NoDestructor<AboutUpdateHandler> handler;
  return *handler;
}

base::RepeatingClosure& Shower() {
  static base::NoDestructor<base::RepeatingClosure> shower;
  return *shower;
}

}  // namespace

void SetAboutWindowShower(base::RepeatingClosure shower) {
  Shower() = std::move(shower);
}

bool MaybeShowAboutWindow() {
  if (!Shower()) {
    return false;
  }
  Shower().Run();
  return true;
}

void SetAboutUpdateHandler(AboutUpdateHandler handler) {
  Handler() = std::move(handler);
}

base::CallbackListSubscription CheckForAboutUpdate(
    AboutUpdateCallback callback) {
  if (!Handler()) {
    callback.Run(AboutUpdateStatus::kNone, std::u16string());
    return {};
  }
  return Handler().Run(std::move(callback));
}

std::string BroVersion() {
  CFStringRef version = base::apple::CFCast<CFStringRef>(
      CFBundleGetValueForInfoDictionaryKey(CFBundleGetMainBundle(),
                                           CFSTR("BroVersion")));
  return version ? base::SysCFStringRefToUTF8(version) : std::string();
}

}  // namespace bro
