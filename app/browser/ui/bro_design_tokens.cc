#include "bro/browser/ui/bro_design_tokens.h"

#include "base/mac/mac_util.h"

namespace bro::tokens {

int WindowCornerRadius() {
  return base::mac::MacOSMajorVersion() >= 26 ? 16 : 10;
}

int WebZoneRadius() {
  return WindowCornerRadius() - kWebZoneMargin;
}

int FloatingSidebarRadius() {
  return WindowCornerRadius() - kFloatingSidebarMargin;
}

}  // namespace bro::tokens
