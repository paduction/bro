#include "bro/browser/webkit/webkit_hook.h"

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/escape.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/webkit/webkit_choices.h"
#include "bro/browser/webkit/webkit_page.h"
#include "components/tabs/public/tab_interface.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/web_contents.h"
#include "net/base/net_errors.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace bro::webkit {

namespace {

// What stays under the WebKit page (seen around the floating sidebar).
std::string EmptyPage(const GURL& url) {
  return "<!doctype html><meta charset=\"utf-8\"><title>" +
         base::EscapeForHTML(url.host()) +
         "</title><style>html{background:#101014}</style>";
}

class WebKitThrottle : public content::NavigationThrottle {
 public:
  explicit WebKitThrottle(content::NavigationThrottleRegistry& registry)
      : content::NavigationThrottle(registry) {}

  // content::NavigationThrottle:
  ThrottleCheckResult WillStartRequest() override {
    content::WebContents* contents = navigation_handle()->GetWebContents();
    WebKitPage* page = WebKitPage::FromWebContents(contents);
    if (page && page->shown()) {
      // A site the user gave back to Chromium goes there once reloaded.
      if (navigation_handle()->GetReloadType() !=
              content::ReloadType::NONE &&
          IsForWebKit()) {
        page->Reload();
        return CANCEL_AND_IGNORE;
      }
      // Back and forward go through the WebKit page's own pages first.
      content::NavigationController& controller = contents->GetController();
      if (navigation_handle()->IsHistory() &&
          controller.GetPendingEntryIndex() >= 0 &&
          page->GoToOffset(controller.GetPendingEntryIndex() -
                           controller.GetLastCommittedEntryIndex())) {
        return CANCEL_AND_IGNORE;
      }
    }
    return Check();
  }
  ThrottleCheckResult WillRedirectRequest() override { return Check(); }
  const char* GetNameForLogging() override { return "BroWebKitThrottle"; }

 private:
  bool IsForWebKit() {
    return OpensWithWebKit(
        profiles::BroProfileOf(navigation_handle()->GetWebContents())
            ->GetPrefs(),
        navigation_handle()->GetURL());
  }

  ThrottleCheckResult Check() {
    if (navigation_handle()->IsPost() || !IsForWebKit()) {
      return PROCEED;
    }
    // A tab being opened is not one yet: decided right after.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&WebKitThrottle::Decide,
                                  weak_factory_.GetWeakPtr()));
    return DEFER;
  }

  void Decide() {
    content::WebContents* contents = navigation_handle()->GetWebContents();
    // Little Bro's and Lookout's cards are no tabs: Chromium's page there.
    if (!tabs::TabInterface::MaybeGetFromContents(contents)) {
      Resume();
      return;
    }
    const GURL url = navigation_handle()->GetURL();
    WebKitPage::Prepare(contents, url);
    // May delete this.
    CancelDeferredNavigation(ThrottleCheckResult(
        CANCEL, net::ERR_BLOCKED_BY_CLIENT, EmptyPage(url)));
  }

  base::WeakPtrFactory<WebKitThrottle> weak_factory_{this};
};

}  // namespace

void MaybeAddWebKitThrottle(content::NavigationThrottleRegistry& registry) {
  if (registry.GetNavigationHandle().IsInPrimaryMainFrame()) {
    registry.AddThrottle(std::make_unique<WebKitThrottle>(registry));
  }
}

void OpenAgain(content::WebContents* contents) {
  const GURL url = contents->GetLastCommittedURL();
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  // In the page's place in the history, and never as a reload (which would
  // go to the engine that shows it).
  content::NavigationController::LoadURLParams params(url);
  params.transition_type = ui::PAGE_TRANSITION_AUTO_TOPLEVEL;
  params.should_replace_current_entry = true;
  contents->GetController().LoadURLWithParams(params);
}

}  // namespace bro::webkit
