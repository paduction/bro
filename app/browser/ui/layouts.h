#ifndef BRO_BROWSER_UI_LAYOUTS_H_
#define BRO_BROWSER_UI_LAYOUTS_H_

#include <string>

#include "bro/browser/spaces/layouts.h"

class Profile;

namespace bro {

class SpacesController;

// Layouts (spaces/layouts.h) of the profile's Bro windows. Saved from the
// command bar's "Dispositions" (⌃⌘L, Fenêtre › Dispositions…), brought back
// there or with ⌃⇧1…9.

// The windows as they stand: each visible Bro window of `profile` (not
// minimized), left to right on the screens.
spaces::Layout CaptureLayout(Profile* profile);
// A name from its windows' Spaces: "Travail · Perso".
std::string DefaultLayoutName(Profile* profile, const spaces::Layout& layout);
// "3 fenêtres sur 2 écrans".
std::u16string DescribeLayout(const spaces::Layout& layout);

// Saves the windows under `name` (the layout of that name is replaced).
void SaveLayout(Profile* profile, const std::string& name);
// Brings back `layout`: each of its windows takes an open window (one
// showing its Space, else one on its screen, else any other) or a new one,
// shows its Space and pages, and goes to its screen and place (or full
// screen there). Other windows stay as they are. `from` (the window the
// command came from) gives the Spaces.
void RestoreLayout(SpacesController* from, const spaces::Layout& layout);
// The `index`-th saved layout (⌃⇧1…9); false when there is none.
bool RestoreLayoutAt(SpacesController* from, size_t index);

// Development aid: --bro-layout-test=ACTION:S;... (once per run, from the
// first window): after S seconds, "log" logs the windows, "arrange" puts the
// first two side by side (the second on the second Space, with a page),
// "spread" puts the second on the right half of the second screen
// ("spread-full": in full screen there), "close"
// closes all but the first window, "save" saves them ("Test"), "scramble"
// moves them all to the first Space and the top left, "restore" brings back
// the first layout.
void StartLayoutTest(SpacesController* controller);

}  // namespace bro

#endif  // BRO_BROWSER_UI_LAYOUTS_H_
