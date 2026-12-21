#ifndef BRO_BROWSER_UI_COOKIE_CONSENT_H_
#define BRO_BROWSER_UI_COOKIE_CONSENT_H_

#include "base/memory/weak_ptr.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

class Profile;

namespace bro {

// "Accepter les cookies automatiquement": Bro's ad blocker refuses cookie
// banners (scriptlets.js, bro-cookies); some leave no way to refuse ("pay or
// accept" walls). The first time one shows, a card asks whether Bro should
// click "Accepter" on them (DefaultBrowserCard, Kind::kCookies); "Oui"
// turns it on (kCookieAutoAcceptPref), "Non" never asks again
// (kCookieAutoAcceptAskedPref). Réglages de Bro › Sites web changes it later.
//
// The finding and clicking: //bro/adblock/cookie_accept.js, run in Chrome's
// internal world of each page (and of consent managers' frames) at
// DOMContentLoaded, while the feature is on or not asked yet.
//
// Attached to each tab (SpacesController).
class CookieConsent : public content::WebContentsObserver,
                      public content::WebContentsUserData<CookieConsent> {
 public:
  CookieConsent(const CookieConsent&) = delete;
  CookieConsent& operator=(const CookieConsent&) = delete;
  ~CookieConsent() override;

 private:
  friend class content::WebContentsUserData<CookieConsent>;
  explicit CookieConsent(content::WebContents* contents);

  // content::WebContentsObserver:
  void DOMContentLoaded(content::RenderFrameHost* frame) override;
  void OnVisibilityChanged(content::Visibility visibility) override;
  void PrimaryPageChanged(content::Page& page) override;
  void OnDidAddMessageToConsole(
      content::RenderFrameHost* source_frame,
      blink::mojom::ConsoleMessageLevel log_level,
      const std::u16string& message,
      int32_t line_no,
      const std::u16string& source_id,
      const std::optional<std::u16string>& untrusted_stack_trace) override;

  // Runs cookie_accept.js in `frame`, if Bro may look there.
  void Run(content::RenderFrameHost* frame);
  // A wall shows: the card, now if the tab shows (else once shown).
  void Ask();
  // The card's answer: saved, and with "Oui", the wall accepted.
  static void OnAnswer(base::WeakPtr<Profile> profile,
                       base::WeakPtr<content::WebContents> contents,
                       bool accept);

  bool ask_when_shown_ = false;
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_COOKIE_CONSENT_H_
