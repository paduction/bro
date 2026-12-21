#import <AppKit/AppKit.h>

#include "bro/browser/ui/mcp_control_ui.h"

namespace bro::mcp {

void CallUserAttention() {
  // Does nothing when Bro is in front.
  [NSApp requestUserAttention:NSInformationalRequest];
}

}  // namespace bro::mcp
