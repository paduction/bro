#ifndef BRO_BROWSER_UI_SHORTCUT_ACTIONS_H_
#define BRO_BROWSER_UI_SHORTCUT_ACTIONS_H_

namespace bro {

class SpacesController;

// The commands that only have a shortcut (IDC_BRO_SPACE_1 and after): the
// Space N, the next one, the previous one, the page's address copied.
// Whether `command_id` is one of them.
bool RunShortcutAction(SpacesController* controller, int command_id);

}  // namespace bro

#endif  // BRO_BROWSER_UI_SHORTCUT_ACTIONS_H_
