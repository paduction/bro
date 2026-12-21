#ifndef BRO_BROWSER_UI_DEFAULT_BROWSER_HOOK_H_
#define BRO_BROWSER_UI_DEFAULT_BROWSER_HOOK_H_

#include "base/functional/callback.h"

// Chromium's "not your default browser" prompt, shown by Bro as the
// prototype's card instead (default_browser_card.h). Dependency-light:
// Chromium's prompt manager calls it once it has decided to ask.
namespace bro {

// `declined` records a "Plus tard" in Chromium's prefs (when to ask again).
// Returns whether Bro showed its card.
using DefaultBrowserPromptHandler =
    base::RepeatingCallback<bool(base::OnceClosure declined)>;

void SetDefaultBrowserPromptHandler(DefaultBrowserPromptHandler handler);
bool HasDefaultBrowserPromptHandler();

// False when Bro has no handler or no window: Chromium shows its own.
bool ShowDefaultBrowserPrompt(base::OnceClosure declined);

// The same for Chromium's "default PDF viewer" infobar: Bro's card asks it
// instead, bottom right of the window.
void SetDefaultPdfPromptHandler(DefaultBrowserPromptHandler handler);
bool ShowDefaultPdfPrompt(base::OnceClosure declined);

}  // namespace bro

#endif  // BRO_BROWSER_UI_DEFAULT_BROWSER_HOOK_H_
