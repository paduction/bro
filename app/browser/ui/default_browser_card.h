#ifndef BRO_BROWSER_UI_DEFAULT_BROWSER_CARD_H_
#define BRO_BROWSER_UI_DEFAULT_BROWSER_CARD_H_

#include <memory>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BrowserWindowInterface;

namespace bro {

class PopoverFrame;

// The prototype's default browser card (docs/design/etape-2): bottom right
// of the window, 20 px from its edges, 328 px wide: "Bro n'est pas votre
// navigateur par défaut", "Définir par défaut" and "Plus tard" (or ×).
// Once Bro is the default: "Bro est votre navigateur par défaut" in a dark
// pill for 2.2 s. Shown when Chromium's prompt manager decides to ask
// (default_browser_hook.h); one card at a time.
class DefaultBrowserCard : public views::WidgetObserver {
 public:
  // The default browser, or the default PDF viewer (Chromium's infobar for
  // it, as the same card: "Ouvrir vos PDF avec Bro"), or "Accepter les
  // cookies automatiquement ?" (cookie_consent.h: "Oui, accepter" runs
  // `accepted`, then "Bro accepte les cookies pour vous" in the pill),
  // "Ouvrir avec le moteur de Safari ?" (webkit_offer.h), or a page that
  // takes too much memory ("Recharger la page") or works too hard in the
  // background ("Mettre en sommeil"; SpacesController, MemoryWatch): `text`
  // is what these two say. `accepted` runs on their button.
  enum class Kind {
    kBrowser,
    kPdf,
    kCookies,
    kWebKit,
    kHeavyPage,
    kBusyPage,
  };

  // Shows the card over `window`. `declined` runs on "Plus tard" (or "Non
  // merci") or ×.
  static void Show(BrowserWindowInterface* window,
                   base::OnceClosure declined,
                   Kind kind = Kind::kBrowser,
                   base::OnceClosure accepted = base::OnceClosure(),
                   const std::u16string& text = std::u16string());
  // Whether a card shows (one at a time).
  static bool IsShowing();
  // Takes the card away if it is of that kind, without an answer.
  static void Dismiss(Kind kind);
  // Development aid (--bro-default-browser-test=done): the pill alone.
  static void ShowDoneForTest(BrowserWindowInterface* window);

  DefaultBrowserCard(const DefaultBrowserCard&) = delete;
  DefaultBrowserCard& operator=(const DefaultBrowserCard&) = delete;
  ~DefaultBrowserCard() override;

  // views::WidgetObserver (the browser window):
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& new_bounds) override;
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  class CardView;
  class DoneView;

  DefaultBrowserCard(views::Widget* parent,
                     base::OnceClosure declined,
                     Kind kind,
                     base::OnceClosure accepted);

  void SetContents(std::unique_ptr<PopoverFrame> frame);
  // The card's bounds on screen, bottom right of the window.
  gfx::Rect CardBounds(PopoverFrame* frame) const;
  void Reposition();
  void SetAsDefault();
  void Decline();
  void ShowDone();
  // Deletes this card (posted).
  void Close();

  const raw_ptr<views::Widget> parent_;
  base::OnceClosure declined_;
  base::OnceClosure accepted_;
  const Kind kind_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<PopoverFrame> frame_ = nullptr;
  base::OneShotTimer done_timer_;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
  base::WeakPtrFactory<DefaultBrowserCard> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_DEFAULT_BROWSER_CARD_H_
