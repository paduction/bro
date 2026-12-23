#include "bro/browser/ui/webkit_offer.h"

#include <set>
#include <utility>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/default_browser_card.h"
#include "bro/browser/webkit/webkit_choices.h"
#include "bro/browser/webkit/webkit_hook.h"
#include "bro/browser/webkit/webkit_page.h"
#include "bro/browser/webkit/webkit_sites.h"
#include "bro/renderer/webkit/refusal_message.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/page.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "third_party/blink/public/mojom/devtools/console_message.mojom.h"
#include "url/gurl.h"

namespace bro {

namespace {

// For a page: the refusals and the clicks that make Bro look at its player.
constexpr int kLooks = 8;
// Between a refusal or a click and the look: the player's time to start.
constexpr base::TimeDelta kAfterRefusal = base::Seconds(3);
constexpr base::TimeDelta kAfterClick = base::Seconds(5);
// How long a click counts as the reason of a refusal (a page's "transient
// activation", and the time it took to say).
constexpr base::TimeDelta kSameClick = base::Seconds(6);

// The state of the frame's players, OfferSignals' words. Run in Chrome's
// internal world, which the page doesn't see.
constexpr char16_t kLook[] = uR"((() => {
  const found = {playing: false, failed: false, waiting: false, empty: false};
  const roots = [document];
  for (const e of document.querySelectorAll('*')) {
    if (e.shadowRoot) roots.push(e.shadowRoot);
  }
  for (const root of roots) {
    for (const media of root.querySelectorAll('video, audio')) {
      if (!media.paused && !media.ended && media.readyState >= 3) {
        found.playing = true;
      }
      const box = media.getBoundingClientRect();
      const area = box.width * box.height;
      if (area < 200 * 112 || box.bottom <= 0 || box.top >= innerHeight ||
          !media.checkVisibility()) {
        continue;
      }
      if (media.error) {
        // Not a load the user or the network stopped.
        found.failed ||= media.error.code >= 3;
      } else if (!media.paused && media.readyState < 3) {
        found.waiting = true;
      } else if (media.readyState === 0 && media.networkState % 3 === 0 &&
                 area >= innerWidth * innerHeight * 0.3) {
        // Its buttons are often beside it, in a box of its size.
        for (let e = media, up = 0; e && up < 4; e = e.parentElement, ++up) {
          const around = e.getBoundingClientRect();
          if (around.width * around.height > area * 1.3) break;
          found.empty ||= e.matches(':hover');
        }
      }
    }
  }
  return found;
})())";

// The sites offered since Bro started.
std::set<std::string>& Offered() {
  static base::NoDestructor<std::set<std::string>> offered;
  return *offered;
}

PrefService* PrefsOf(content::WebContents* contents) {
  return profiles::BroProfileOf(contents)
      ->GetPrefs();
}

}  // namespace

WebKitOffer::WebKitOffer(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<WebKitOffer>(*contents) {}

WebKitOffer::~WebKitOffer() = default;

void WebKitOffer::OnDidAddMessageToConsole(
    content::RenderFrameHost* source_frame,
    blink::mojom::ConsoleMessageLevel log_level,
    const std::u16string& message,
    int32_t line_no,
    const std::u16string& source_id,
    const std::optional<std::u16string>& untrusted_stack_trace) {
  if (log_level != blink::mojom::ConsoleMessageLevel::kVerbose ||
      !source_frame || !source_frame->GetPage().IsPrimary()) {
    return;
  }
  const bool clicked =
      base::EqualsASCII(message, webkit::kRefusedAfterClickMessage);
  if (!clicked && !base::EqualsASCII(message, webkit::kRefusedMessage)) {
    return;
  }
  refused_ = true;
  if (!MayOffer()) {
    return;
  }
  if (!refused_frame_) {
    looks_left_ = kLooks;
  }
  refused_frame_ = source_frame->GetGlobalId();
  signals_.clicked |= clicked;
  // One click may lead to several: a page that tries one setting after
  // another.
  if (clicked &&
      base::TimeTicks::Now() - last_clicked_refusal_ > kSameClick) {
    ++signals_.refusals_after_click;
    last_clicked_refusal_ = base::TimeTicks::Now();
  }
  LookSoon(kAfterRefusal);
}

void WebKitOffer::DidGetUserInteraction(const blink::WebInputEvent& event) {
  if (!refused_frame_ ||
      (event.GetType() != blink::WebInputEvent::Type::kMouseDown &&
       event.GetType() != blink::WebInputEvent::Type::kRawKeyDown)) {
    return;
  }
  signals_.clicked = true;
  LookSoon(kAfterClick);
}

void WebKitOffer::OnVisibilityChanged(content::Visibility visibility) {
  if (visibility == content::Visibility::VISIBLE) {
    if (std::exchange(offer_when_shown_, false)) {
      Offer();
    }
  } else if (showing_) {
    // Not over another tab.
    Dismiss();
    Offered().erase(
        webkit::WebKitSiteName(web_contents()->GetLastCommittedURL()));
    offer_when_shown_ = true;
  }
}

void WebKitOffer::PrimaryPageChanged(content::Page& page) {
  refused_ = false;
  refused_frame_ = {};
  signals_ = {};
  looks_left_ = 0;
  last_clicked_refusal_ = {};
  timer_.Stop();
  weak_factory_.InvalidateWeakPtrs();
  offer_when_shown_ = false;
  Dismiss();
}

void WebKitOffer::WebContentsDestroyed() {
  timer_.Stop();
  Dismiss();
}

bool WebKitOffer::MayOffer() const {
  content::WebContents* contents = web_contents();
  const GURL& url = contents->GetLastCommittedURL();
  const PrefService* prefs = PrefsOf(contents);
  content::NavigationEntry* entry =
      contents->GetController().GetLastCommittedEntry();
  // Little Bro's and Lookout's cards are no tabs; a page made by a form can't
  // be opened again as it is.
  if (!url.SchemeIsHTTPOrHTTPS() || !entry || entry->GetHasPostData() ||
      !tabs::TabInterface::MaybeGetFromContents(contents) ||
      !prefs->GetBoolean(spaces::kWebKitSitesPref)) {
    return false;
  }
  const auto* page = webkit::WebKitPage::FromWebContents(contents);
  return !(page && page->shown()) &&
         (webkit::OpensWithWebKit(prefs, url) ||
          (!webkit::IsChosen(prefs, url) &&
           !webkit::IsOfferDeclined(prefs, url) &&
           !Offered().contains(webkit::WebKitSiteName(url))));
}

void WebKitOffer::LookSoon(base::TimeDelta delay) {
  if (looks_left_ <= 0 || timer_.IsRunning()) {
    return;
  }
  --looks_left_;
  timer_.Start(FROM_HERE, delay, this, &WebKitOffer::Look);
}

void WebKitOffer::Look() {
  content::RenderFrameHost* frame =
      content::RenderFrameHost::FromID(refused_frame_);
  if (!frame || !frame->IsRenderFrameLive() || !frame->GetPage().IsPrimary() ||
      !MayOffer()) {
    return;
  }
  if (web_contents()->IsCurrentlyAudible() ||
      web_contents()->GetCurrentlyPlayingVideoCount() > 0) {
    // Maybe an ad before the film: the next click looks again.
    signals_.waiting_looks = 0;
    return;
  }
  frame->ExecuteJavaScriptInIsolatedWorld(
      kLook,
      base::BindOnce(&WebKitOffer::OnLooked, weak_factory_.GetWeakPtr()),
      ISOLATED_WORLD_ID_CHROME_INTERNAL);
}

void WebKitOffer::OnLooked(base::Value found) {
  const base::DictValue* dict = found.GetIfDict();
  if (!dict) {
    return;
  }
  const auto is = [dict](std::string_view key) {
    return dict->FindBool(key).value_or(false);
  };
  signals_.playing = is("playing");
  signals_.failed = is("failed");
  signals_.empty_under_pointer = is("empty");
  signals_.waiting_looks = is("waiting") ? signals_.waiting_looks + 1 : 0;
  if (webkit::ShouldOffer(signals_)) {
    Offer();
  } else if (signals_.waiting_looks > 0) {
    LookSoon(kAfterClick);
  }
}

void WebKitOffer::Offer() {
  content::WebContents* contents = web_contents();
  if (showing_ || !MayOffer()) {
    return;
  }
  const GURL url = contents->GetLastCommittedURL();
  if (webkit::OpensWithWebKit(PrefsOf(contents), url)) {
    // In the list, and reached within a page of the site that isn't.
    webkit::OpenAgain(contents);
    return;
  }
  if (contents->GetVisibility() != content::Visibility::VISIBLE) {
    offer_when_shown_ = true;
    return;
  }
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  // One card at a time: another click will ask.
  if (!tab->GetBrowserWindowInterface() || DefaultBrowserCard::IsShowing()) {
    return;
  }
  showing_ = true;
  Offered().insert(webkit::WebKitSiteName(url));
  DefaultBrowserCard::Show(
      tab->GetBrowserWindowInterface(),
      base::BindOnce(&WebKitOffer::OnAnswer, contents->GetWeakPtr(), url,
                     false),
      DefaultBrowserCard::Kind::kWebKit,
      base::BindOnce(&WebKitOffer::OnAnswer, contents->GetWeakPtr(), url,
                     true));
}

void WebKitOffer::Dismiss() {
  if (std::exchange(showing_, false)) {
    DefaultBrowserCard::Dismiss(DefaultBrowserCard::Kind::kWebKit);
  }
}

// static
void WebKitOffer::OnAnswer(base::WeakPtr<content::WebContents> contents,
                           const GURL& url,
                           bool accept) {
  // The card goes with its page.
  if (!contents) {
    return;
  }
  if (WebKitOffer* offer = FromWebContents(contents.get())) {
    offer->showing_ = false;
  }
  if (!accept) {
    webkit::DeclineOffer(PrefsOf(contents.get()), url);
    return;
  }
  webkit::SetOpensWithWebKit(PrefsOf(contents.get()), url, true);
  webkit::OpenAgain(contents.get());
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(WebKitOffer);

}  // namespace bro
