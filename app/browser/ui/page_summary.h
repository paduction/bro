#ifndef BRO_BROWSER_UI_PAGE_SUMMARY_H_
#define BRO_BROWSER_UI_PAGE_SUMMARY_H_

#include <string>
#include <string_view>

#include "base/functional/callback_forward.h"

namespace bro {

class SpacesController;

// "Résumer la page" (the command bar): Apple's on-device model (apple_ai.h)
// sums the shown page up in a few points, in a card at the top right of the
// page ("Résumé en cours…" first), with "Copier". A click elsewhere closes
// it.
void SummarizeActivePage(SpacesController* controller);

// "Demander à cette page" (the command bar, for a text that reads like a
// question): the answer in the same card, over the passage it comes from.
void AskActivePage(SpacesController* controller, std::u16string question);
// Whether `text` reads like a question: "?" at its end, or a first word that
// asks (French or English), with two words more.
bool LooksLikeQuestion(std::u16string_view text);

// "Ranger les onglets du jour" (the command bar): the model proposes groups
// for the active Space's today tabs; a card shows them, and "Ranger" puts
// the tabs in them (each group under its title in the sidebar).
void TidyTodayTabs(SpacesController* controller);

// "Ranger" beside "Nettoyer" (Arc's Tidy): the same groups, without the
// card. `found` gets the change to make (null: nothing to do, a card says
// why), so the sidebar can run it between its fades.
void TidyTodayTabsNow(SpacesController* controller,
                      base::OnceCallback<void(base::OnceClosure apply)> found);

}  // namespace bro

#endif  // BRO_BROWSER_UI_PAGE_SUMMARY_H_
