#include "bro/browser/ui/forget_site.h"

#include <memory>
#include <utility>

#include "base/barrier_closure.h"
#include "bro/browser/webkit/webkit_page.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/task/cancelable_task_tracker.h"
#include "bro/browser/spaces/space_partitions.h"
#include "chrome/browser/browsing_data/chrome_browsing_data_remover_constants.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/tab_restore_service.h"
#include "content/public/browser/browsing_data_filter_builder.h"
#include "content/public/browser/browsing_data_remover.h"
#include "content/public/browser/storage_partition.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "services/network/public/mojom/clear_data_filter.mojom.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "url/gurl.h"

namespace bro {

namespace {

namespace rcd = net::registry_controlled_domains;

// What a site leaves behind, without the history (which Chromium's remover
// only clears whole, filter or not: crbug.com/40152186).
constexpr uint64_t kSiteDataTypes =
    chrome_browsing_data_remover::DATA_TYPE_SITE_DATA |
    content::BrowsingDataRemover::DATA_TYPE_CACHE |
    content::BrowsingDataRemover::DATA_TYPE_PREFETCH_CACHE |
    content::BrowsingDataRemover::DATA_TYPE_PRERENDER_CACHE;

std::unique_ptr<content::BrowsingDataFilterBuilder> Filter(
    const std::string& domain) {
  auto filter = content::BrowsingDataFilterBuilder::Create(
      content::BrowsingDataFilterBuilder::Mode::kDelete);
  filter->AddRegisterableDomain(domain);
  return filter;
}

bool OfDomain(const GURL& url, const std::string& domain) {
  return url.is_valid() && (url.host() == domain || url.DomainIs(domain));
}

// The profile's own storage, through Chromium's remover (it also clears what
// Chrome keeps about the site: usage data, its network state…).
class ProfileRemoval : public content::BrowsingDataRemover::Observer {
 public:
  static void Start(Profile* profile,
                    const std::string& domain,
                    base::OnceClosure done) {
    // Owns itself until the remover is done.
    auto* removal = new ProfileRemoval(profile->GetBrowsingDataRemover(),
                                       std::move(done));
    removal->remover_->RemoveWithFilterAndReply(
        base::Time(), base::Time::Max(), kSiteDataTypes,
        content::BrowsingDataRemover::ORIGIN_TYPE_UNPROTECTED_WEB |
            content::BrowsingDataRemover::ORIGIN_TYPE_PROTECTED_WEB,
        Filter(domain), removal);
  }

 private:
  ProfileRemoval(content::BrowsingDataRemover* remover, base::OnceClosure done)
      : remover_(remover), done_(std::move(done)) {
    remover_->AddObserver(this);
  }
  ~ProfileRemoval() override { remover_->RemoveObserver(this); }

  void OnBrowsingDataRemoverDone(uint64_t failed_data_types) override {
    std::move(done_).Run();
    delete this;
  }

  raw_ptr<content::BrowsingDataRemover> remover_;
  base::OnceClosure done_;
};

// A separate Space's storage partition: its cookies, site data and caches of
// the site.
void ClearPartitionOf(Profile* profile,
                      const std::string& partition,
                      const std::string& domain,
                      base::OnceClosure done) {
  content::StoragePartition* storage = profile->GetStoragePartition(
      spaces::PartitionConfig(profile, partition), /*can_create=*/true);
  if (!storage) {
    std::move(done).Run();
    return;
  }
  base::RepeatingClosure step = base::BarrierClosure(2, std::move(done));
  std::unique_ptr<content::BrowsingDataFilterBuilder> filter = Filter(domain);
  storage->ClearData(content::StoragePartition::REMOVE_DATA_MASK_ALL,
                     filter.get(), /*storage_key_policy_matcher=*/{},
                     filter->BuildCookieDeletionFilter(),
                     /*perform_storage_cleanup=*/true, base::Time(),
                     base::Time::Max(), step);
  storage->GetNetworkContext()->ClearHttpCache(
      base::Time(), base::Time::Max(), filter->BuildNetworkServiceFilter(),
      step);
}

// The history's pages of the site (all of them: max_count 0), then gone with
// their visits, favicons and the omnibox's shortcuts to them.
void ClearHistory(Profile* profile,
                  const std::string& domain,
                  base::OnceClosure done) {
  history::HistoryService* history = HistoryServiceFactory::GetForProfile(
      profile, ServiceAccessType::EXPLICIT_ACCESS);
  if (!history) {
    std::move(done).Run();
    return;
  }
  history::QueryOptions options;
  options.hostname_suffix = domain;
  options.max_count = 0;
  options.duplicate_policy = history::QueryOptions::REMOVE_ALL_DUPLICATES;
  // UI thread only, like the forgetting; lives as long as Bro.
  static base::NoDestructor<base::CancelableTaskTracker> tracker;
  history->QueryHistory(
      std::u16string(), options,
      base::BindOnce(
          [](base::WeakPtr<history::HistoryService> history,
             std::string domain, base::OnceClosure done,
             history::QueryResults results) {
            std::vector<GURL> urls;
            for (const history::URLResult& result : results) {
              // The suffix also matches "notlemonde.fr": only the site.
              if (OfDomain(result.url(), domain)) {
                urls.push_back(result.url());
              }
            }
            if (history && !urls.empty()) {
              history->DeleteURLs(urls);
            }
            std::move(done).Run();
          },
          history->AsWeakPtr(), domain, std::move(done)),
      tracker.get());
}

}  // namespace

std::string ForgetSiteDomain(const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS() || url.host().empty()) {
    return std::string();
  }
  const std::string domain =
      rcd::GetDomainAndRegistry(url, rcd::INCLUDE_PRIVATE_REGISTRIES);
  return domain.empty() ? std::string(url.host()) : domain;
}

void ForgetSite(Profile* profile,
                const std::string& domain,
                const std::vector<std::string>& partitions,
                base::OnceClosure done) {
  if (domain.empty()) {
    std::move(done).Run();
    return;
  }
  webkit::ForgetWebKitSite(profile, partitions, domain);
  size_t steps = 2;  // The profile's storage, the history.
  for (const std::string& partition : partitions) {
    steps += !partition.empty();
  }
  base::RepeatingClosure step = base::BarrierClosure(steps, std::move(done));
  ProfileRemoval::Start(profile, domain, step);
  for (const std::string& partition : partitions) {
    if (!partition.empty()) {
      ClearPartitionOf(profile, partition, domain, step);
    }
  }
  ClearHistory(profile, domain, step);
  // The recently closed tabs (⇧⌘T) keep the pages they had.
  if (sessions::TabRestoreService* closed =
          TabRestoreServiceFactory::GetForProfile(profile)) {
    closed->DeleteNavigationEntries(base::BindRepeating(
        [](const std::string& domain,
           const sessions::SerializedNavigationEntry& entry) {
          return OfDomain(entry.virtual_url(), domain) ||
                 OfDomain(entry.original_request_url(), domain);
        },
        domain));
  }
}

}  // namespace bro
