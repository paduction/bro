#ifndef BRO_BROWSER_SHORTCUTS_SHORTCUT_EVENT_MAC_H_
#define BRO_BROWSER_SHORTCUTS_SHORTCUT_EVENT_MAC_H_

#include "bro/browser/shortcuts/shortcut.h"

@class NSEvent;

namespace bro::shortcuts {

// What a key down event says, for Candidates().
KeyPress KeyPressFromEvent(NSEvent* event);

}  // namespace bro::shortcuts

#endif  // BRO_BROWSER_SHORTCUTS_SHORTCUT_EVENT_MAC_H_
