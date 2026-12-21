#ifndef BRO_BROWSER_UI_WEBKIT_OFFER_H_
#define BRO_BROWSER_UI_WEBKIT_OFFER_H_

#include <string>

#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "bro/browser/webkit/webkit_offer_rules.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

class GURL;

namespace bro {

// "Ouvrir avec le moteur de Safari ?": a page in Chromium asked for Widevine,
// which Bro doesn't have, was refused, and its player doesn't start: a card
// (DefaultBrowserCard, Kind::kWebKit) offers to open the site with macOS's
// engine from now on (webkit/webkit_choices.h). Nothing moves by itself, so
// nothing typed in the page is lost; only a page the list already gives to
// that engine, reached without a navigation of the tab, goes there directly.
//
// Offered once for a site in a session, never again after "Non merci", nor
// where the user chose Chromium. A page in macOS's engine is never sent back.
//
// Attached to each tab (SpacesController); it only looks at a page that was
// refused, a few times at most.
class WebKitOffer : public content::WebContentsObserver,
                    public content::WebContentsUserData<WebKitOffer> {
 public:
  WebKitOffer(const WebKitOffer&) = delete;
  WebKitOffer& operator=(const WebKitOffer&) = delete;
  ~WebKitOffer() override;

  // The page shown asked for Widevine and was refused, whatever the user
  // answered before.
  bool refused() const { return refused_; }

 private:
  friend class content::WebContentsUserData<WebKitOffer>;
  explicit WebKitOffer(content::WebContents* contents);

  // content::WebContentsObserver:
  void OnDidAddMessageToConsole(
      content::RenderFrameHost* source_frame,
      blink::mojom::ConsoleMessageLevel log_level,
      const std::u16string& message,
      int32_t line_no,
      const std::u16string& source_id,
      const std::optional<std::u16string>& untrusted_stack_trace) override;
  void DidGetUserInteraction(const blink::WebInputEvent& event) override;
  void OnVisibilityChanged(content::Visibility visibility) override;
  void PrimaryPageChanged(content::Page& page) override;
  void WebContentsDestroyed() override;

  // Whether the page may be offered at all.
  bool MayOffer() const;
  void LookSoon(base::TimeDelta delay);
  void Look();
  void OnLooked(base::Value found);
  void Offer();
  // Takes the card away, unanswered.
  void Dismiss();
  static void OnAnswer(base::WeakPtr<content::WebContents> contents,
                       const GURL& url,
                       bool accept);

  // Of the page shown.
  bool refused_ = false;
  content::GlobalRenderFrameHostId refused_frame_;
  webkit::OfferSignals signals_;
  int looks_left_ = 0;
  base::TimeTicks last_clicked_refusal_;
  base::OneShotTimer timer_;

  // The card shows, or would if the tab did.
  bool showing_ = false;
  bool offer_when_shown_ = false;

  // The looks under way.
  base::WeakPtrFactory<WebKitOffer> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_WEBKIT_OFFER_H_
