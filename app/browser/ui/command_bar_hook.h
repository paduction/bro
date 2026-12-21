#ifndef BRO_BROWSER_UI_COMMAND_BAR_HOOK_H_
#define BRO_BROWSER_UI_COMMAND_BAR_HOOK_H_

#include "base/functional/callback.h"

class BrowserWindowInterface;

// Bro's window commands (IDC_BRO_* in chrome_command_ids.h: the command bar,
// split, send to a screen...), run by the window's sidebar, and ⌘T, which
// opens the command bar. Dependency-light: Chromium's browser command
// controller calls it.
namespace bro {

// Runs `command_id`; returns whether it was handled.
using CommandHandler = base::RepeatingCallback<bool(int command_id)>;

// One handler per window; a null callback removes it.
void SetCommandHandler(BrowserWindowInterface* window, CommandHandler handler);

// False when the window has no handler (not a Bro window) or the command was
// not handled.
bool RunCommand(BrowserWindowInterface* window, int command_id);

// Whether `command_id` is one of Bro's (IDC_BRO_FIRST..IDC_BRO_LAST).
bool IsBroCommand(int command_id);

// ⌘T: opens the window's command bar; false when it has none (Chromium then
// opens a new tab as usual).
bool ShowCommandBar(BrowserWindowInterface* window);

}  // namespace bro

#endif  // BRO_BROWSER_UI_COMMAND_BAR_HOOK_H_
