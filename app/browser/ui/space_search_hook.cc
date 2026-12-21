#include "bro/browser/ui/space_search_hook.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/webkit/webkit_hook.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/restore_type.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/page_transition_types.h"

namespace bro {

namespace {

SpaceSearchRewriter& Rewriter() {
  static base::NoDestructor<SpaceSearchRewriter> rewriter;
  return *rewriter;
}

class SpaceSearchThrottle : public content::NavigationThrottle {
 public:
  explicit SpaceSearchThrottle(content::NavigationThrottleRegistry& registry)
      : content::NavigationThrottle(registry) {}

  // content::NavigationThrottle:
  ThrottleCheckResult WillStartRequest() override {
    const std::optional<GURL> url = Rewrite();
    if (!url) {
      // A tab being opened (a page's menu, « Rechercher … »): in its window
      // in a moment.
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&SpaceSearchThrottle::CheckAgain,
                                    weak_factory_.GetWeakPtr()));
      return DEFER;
    }
    if (!url->is_valid()) {
      return PROCEED;
    }
    LoadSoon(*url);
    return CANCEL_AND_IGNORE;
  }
  const char* GetNameForLogging() override { return "BroSpaceSearchThrottle"; }

 private:
  std::optional<GURL> Rewrite() {
    return Rewriter().Run(navigation_handle()->GetWebContents(),
                          navigation_handle()->GetURL());
  }

  void CheckAgain() {
    const std::optional<GURL> url = Rewrite();
    if (!url || !url->is_valid()) {
      Resume();
      return;
    }
    LoadSoon(*url);
    CancelDeferredNavigation(CANCEL_AND_IGNORE);  // Deletes this.
  }

  // The search, with the Space's engine, as a new navigation of the tab.
  void LoadSoon(const GURL& url) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<content::WebContents> contents, GURL url,
               ui::PageTransition transition) {
              if (contents) {
                contents->GetController().LoadURL(url, content::Referrer(),
                                                  transition, std::string());
              }
            },
            navigation_handle()->GetWebContents()->GetWeakPtr(), url,
            navigation_handle()->GetPageTransition()));
  }

  base::WeakPtrFactory<SpaceSearchThrottle> weak_factory_{this};
};

}  // namespace

void SetSpaceSearchRewriter(SpaceSearchRewriter rewriter) {
  if (!Rewriter()) {
    Rewriter() = std::move(rewriter);
  }
}

void MaybeAddSpaceSearchThrottle(
    content::NavigationThrottleRegistry& registry) {
  // The protected players, opened with macOS's engine: here, with no other
  // line of Chromium to change.
  webkit::MaybeAddWebKitThrottle(registry);
  content::NavigationHandle& handle = registry.GetNavigationHandle();
  const ui::PageTransition transition = handle.GetPageTransition();
  // The default engine's searches: the address field's (generated from what
  // was typed, or a suggestion) and a page menu's (a link the browser opens).
  // Not an address typed, an engine chosen by its keyword, nor history.
  if (!Rewriter() || !handle.IsInPrimaryMainFrame() ||
      handle.IsRendererInitiated() || handle.IsHistory() ||
      handle.GetRestoreType() == content::RestoreType::kRestored ||
      (transition & ui::PAGE_TRANSITION_FORWARD_BACK) ||
      !(ui::PageTransitionCoreTypeIs(transition,
                                     ui::PAGE_TRANSITION_GENERATED) ||
        ui::PageTransitionCoreTypeIs(transition, ui::PAGE_TRANSITION_LINK))) {
    return;
  }
  registry.AddThrottle(std::make_unique<SpaceSearchThrottle>(registry));
}

}  // namespace bro
