#include "bro/browser/adblock/bro_adblock.h"

#include <memory>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/path_service.h"
#include "bro/browser/adblock/adblock_hooks.h"
#include "bro/browser/adblock/list_manager.h"
#include "components/subresource_filter/content/browser/content_subresource_filter_throttle_manager.h"
#include "components/subresource_filter/content/browser/safe_browsing_page_activation_throttle.h"
#include "components/subresource_filter/content/browser/subresource_filter_observer_manager.h"
#include "components/subresource_filter/core/common/activation_decision.h"
#include "components/subresource_filter/core/mojom/subresource_filter.mojom.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"

namespace bro::adblock {

namespace {

using subresource_filter::ActivationDecision;
using subresource_filter::mojom::ActivationLevel;

// Activates the filter on every page, unless the user allowed the site
// (Chromium's profile delegate applies the "Ads" site setting).
class PageActivationThrottle : public content::NavigationThrottle {
 public:
  PageActivationThrottle(
      content::NavigationThrottleRegistry& registry,
      subresource_filter::SafeBrowsingPageActivationThrottle::Delegate*
          delegate)
      : content::NavigationThrottle(registry), delegate_(delegate) {}

  // content::NavigationThrottle:
  ThrottleCheckResult WillProcessResponse() override {
    content::NavigationHandle* handle = navigation_handle();
    ActivationLevel level =
        IsActive() ? ActivationLevel::kEnabled : ActivationLevel::kDisabled;
    ActivationDecision decision = IsActive()
                                      ? ActivationDecision::ACTIVATED
                                      : ActivationDecision::ACTIVATION_DISABLED;
    if (delegate_) {
      level = delegate_->OnPageActivationComputed(handle, level, &decision);
    }
    subresource_filter::mojom::ActivationState state;
    state.activation_level = level;
    if (auto* observers =
            subresource_filter::SubresourceFilterObserverManager::
                FromWebContents(handle->GetWebContents())) {
      observers->NotifyPageActivationComputed(handle, state);
    }
    return PROCEED;
  }
  const char* GetNameForLogging() override {
    return "BroPageActivationThrottle";
  }

 private:
  const raw_ptr<
      subresource_filter::SafeBrowsingPageActivationThrottle::Delegate>
      delegate_;
};

// The rules shipped in the app: Resources/bro_adblock on macOS, next to the
// executable elsewhere.
base::FilePath BundledRulesDir() {
  base::FilePath assets;
  base::PathService::Get(base::DIR_ASSETS, &assets);
  return assets.Append(FILE_PATH_LITERAL("bro_adblock"));
}

}  // namespace

void Start(subresource_filter::RulesetService* service,
           const base::FilePath& user_data_dir) {
  if (!service) {
    return;
  }
  SetActive(true);
  subresource_filter::ContentSubresourceFilterThrottleManager::
      SetPageActivationThrottleFactory(base::BindRepeating(
          [](content::NavigationThrottleRegistry& registry,
             subresource_filter::SafeBrowsingPageActivationThrottle::Delegate*
                 delegate) -> std::unique_ptr<content::NavigationThrottle> {
            return std::make_unique<PageActivationThrottle>(registry,
                                                            delegate);
          }));
  ListManager::Get().Start(service, user_data_dir, BundledRulesDir());
}

}  // namespace bro::adblock
