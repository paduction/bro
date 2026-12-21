#include "bro/browser/spaces/space_partitions.h"

#include <map>
#include <set>
#include <utility>

#include "base/barrier_closure.h"
#include "base/containers/flat_map.h"
#include "base/containers/span.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/memory/ref_counted.h"
#include "base/functional/callback_helpers.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/spaces/tab_space_registry.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "crypto/hash.h"
#include "net/cookies/canonical_cookie.h"
#include "net/cookies/cookie_access_result.h"
#include "net/cookies/cookie_options.h"
#include "net/cookies/cookie_util.h"
#include "net/cookies/unique_cookie_key.h"
#include "services/network/public/mojom/clear_data_filter.mojom.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "url/gurl.h"

namespace bro::spaces {

namespace {

base::flat_map<BrowserWindowInterface*, PartitionProvider>& Providers() {
  static base::NoDestructor<
      base::flat_map<BrowserWindowInterface*, PartitionProvider>>
      providers;
  return *providers;
}

// The cookies gathered for MergeSignIns().
struct SignIns : base::RefCounted<SignIns> {
  std::vector<net::CanonicalCookie> profile;
  std::vector<net::CanonicalCookie> spaces;

 private:
  friend class base::RefCounted<SignIns>;
  ~SignIns() = default;
};

bool UsedLater(const net::CanonicalCookie& a, const net::CanonicalCookie& b) {
  return a.LastAccessDate() != b.LastAccessDate()
             ? a.LastAccessDate() > b.LastAccessDate()
             : a.CreationDate() > b.CreationDate();
}

// The Spaces' cookies that the profile lacks, or that were used after its
// own, set in it; then written to disk.
void CopyNewest(content::BrowserContext* context,
                scoped_refptr<SignIns> sign_ins,
                base::OnceClosure done) {
  // Each cookie's most recently used copy, and whether a Space's.
  std::map<net::UniqueCookieKey, std::pair<const net::CanonicalCookie*, bool>>
      newest;
  for (const net::CanonicalCookie& cookie : sign_ins->profile) {
    newest.emplace(cookie.UniqueKey(), std::make_pair(&cookie, false));
  }
  const base::Time now = base::Time::Now();
  for (const net::CanonicalCookie& cookie : sign_ins->spaces) {
    if (cookie.IsExpired(now)) {
      continue;
    }
    auto [it, added] =
        newest.emplace(cookie.UniqueKey(), std::make_pair(&cookie, true));
    if (!added && UsedLater(cookie, *it->second.first)) {
      it->second = {&cookie, true};
    }
  }
  std::vector<const net::CanonicalCookie*> copies;
  for (const auto& [key, copy] : newest) {
    if (copy.second) {
      copies.push_back(copy.first);
    }
  }
  network::mojom::CookieManager* cookies =
      context->GetDefaultStoragePartition()->GetCookieManagerForBrowserProcess();
  base::RepeatingClosure set = base::BarrierClosure(
      copies.size(),
      base::BindOnce(
          [](content::BrowserContext* context, scoped_refptr<SignIns>,
             base::OnceClosure done) {
            context->GetDefaultStoragePartition()
                ->GetCookieManagerForBrowserProcess()
                ->FlushCookieStore(std::move(done));
          },
          context, sign_ins, std::move(done)));
  for (const net::CanonicalCookie* cookie : copies) {
    cookies->SetCanonicalCookie(
        *cookie,
        net::cookie_util::SimulatedCookieSource(
            *cookie, cookie->SecureAttribute() ? "https" : "http"),
        net::CookieOptions::MakeAllInclusive(),
        base::BindOnce([](base::RepeatingClosure set,
                          net::CookieAccessResult) { set.Run(); },
                       set));
  }
}

}  // namespace

content::StoragePartitionConfig PartitionConfig(content::BrowserContext* context,
                                                const std::string& partition) {
  return partition.empty()
             ? content::StoragePartitionConfig::CreateDefault(context)
             : content::StoragePartitionConfig::Create(
                   context, kPartitionDomain, partition, /*in_memory=*/false);
}

std::string PartitionOf(content::WebContents* contents) {
  const content::StoragePartitionConfig config =
      contents->GetPrimaryMainFrame()->GetStoragePartition()->GetConfig();
  return config.partition_domain() == kPartitionDomain
             ? config.partition_name()
             : std::string();
}

scoped_refptr<content::SiteInstance> SiteInstanceFor(
    content::BrowserContext* context,
    const std::string& partition,
    const GURL& url) {
  if (partition.empty()) {
    return nullptr;
  }
  return content::SiteInstance::CreateForFixedStoragePartition(
      context, url, PartitionConfig(context, partition));
}

std::string PartitionOfSpace(PrefService* prefs, const std::string& space_id) {
  if (!prefs || space_id.empty()) {
    return std::string();
  }
  for (const Space& space : LoadSpaces(prefs)) {
    if (space.id == space_id) {
      return space.partition;
    }
  }
  return std::string();
}

scoped_refptr<content::SiteInstance> SiteInstanceForRestoredTab(
    content::BrowserContext* context,
    PrefService* prefs,
    const std::map<std::string, std::string>& tab_data,
    const GURL& url) {
  // A favorite's tab belongs to no Space: the profile's partition.
  if (tab_data.contains(kFavoriteKey)) {
    return nullptr;
  }
  auto it = tab_data.find(kSpaceKey);
  if (it == tab_data.end()) {
    return nullptr;
  }
  return SiteInstanceFor(context, PartitionOfSpace(prefs, it->second), url);
}

void SetNewTabPartitionProvider(BrowserWindowInterface* window,
                                PartitionProvider provider) {
  if (provider) {
    Providers()[window] = std::move(provider);
  } else {
    Providers().erase(window);
  }
}

scoped_refptr<content::SiteInstance> SiteInstanceForNewTab(
    BrowserWindowInterface* window,
    content::BrowserContext* context,
    const GURL& url) {
  auto it = Providers().find(window);
  if (it == Providers().end()) {
    return nullptr;
  }
  return SiteInstanceFor(context, it->second.Run(), url);
}

base::FilePath PartitionDirectory(const base::FilePath& profile_path,
                                  const std::string& partition) {
  const auto hash = crypto::hash::Sha256(partition);
  return profile_path.Append(FILE_PATH_LITERAL("Storage"))
      .Append(FILE_PATH_LITERAL("ext"))
      .AppendASCII(kPartitionDomain)
      .AppendASCII(base::HexEncode(base::span(hash).first<6>()));
}

void ClearPartition(content::BrowserContext* context,
                    const std::string& partition) {
  if (partition.empty()) {
    return;  // The profile's own: never.
  }
  content::StoragePartition* storage = context->GetStoragePartition(
      PartitionConfig(context, partition), /*can_create=*/false);
  if (!storage) {
    return;
  }
  storage->ClearData(content::StoragePartition::REMOVE_DATA_MASK_ALL,
                     /*filter_builder=*/nullptr,
                     /*storage_key_policy_matcher=*/{},
                     network::mojom::CookieDeletionFilter::New(),
                     /*perform_storage_cleanup=*/true, base::Time(),
                     base::Time::Max(), base::DoNothing());
  storage->GetNetworkContext()->ClearHttpCache(
      base::Time(), base::Time::Max(), /*filter=*/nullptr, base::DoNothing());
  storage->ClearCodeCaches(base::Time(), base::Time::Max(),
                           base::NullCallback(), base::DoNothing());
}

void RemoveUnusedPartitions(const base::FilePath& profile_path,
                            const std::vector<std::string>& in_use) {
  std::set<base::FilePath> keep;
  for (const std::string& partition : in_use) {
    if (!partition.empty()) {
      keep.insert(PartitionDirectory(profile_path, partition));
    }
  }
  const base::FilePath domain = PartitionDirectory(profile_path, "").DirName();
  base::ThreadPool::PostTask(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      base::BindOnce(
          [](base::FilePath domain, std::set<base::FilePath> keep) {
            base::FileEnumerator directories(
                domain, /*recursive=*/false,
                base::FileEnumerator::DIRECTORIES);
            for (base::FilePath directory = directories.Next();
                 !directory.empty(); directory = directories.Next()) {
              if (!keep.contains(directory)) {
                base::DeletePathRecursively(directory);
              }
            }
          },
          domain, std::move(keep)));
}

void MergeSignIns(content::BrowserContext* context,
                  const std::vector<std::string>& partitions,
                  base::OnceClosure done) {
  auto sign_ins = base::MakeRefCounted<SignIns>();
  std::vector<content::StoragePartition*> sources;
  for (const std::string& partition : partitions) {
    if (!partition.empty()) {
      sources.push_back(context->GetStoragePartition(
          PartitionConfig(context, partition), /*can_create=*/true));
    }
  }
  base::RepeatingClosure gathered = base::BarrierClosure(
      sources.size() + 1,
      base::BindOnce(&CopyNewest, context, sign_ins, std::move(done)));
  context->GetDefaultStoragePartition()
      ->GetCookieManagerForBrowserProcess()
      ->GetAllCookies(base::BindOnce(
          [](scoped_refptr<SignIns> sign_ins, base::RepeatingClosure gathered,
             const std::vector<net::CanonicalCookie>& cookies) {
            sign_ins->profile = cookies;
            gathered.Run();
          },
          sign_ins, gathered));
  for (content::StoragePartition* source : sources) {
    source->GetCookieManagerForBrowserProcess()->GetAllCookies(base::BindOnce(
        [](scoped_refptr<SignIns> sign_ins, base::RepeatingClosure gathered,
           const std::vector<net::CanonicalCookie>& cookies) {
          sign_ins->spaces.insert(sign_ins->spaces.end(), cookies.begin(),
                                  cookies.end());
          gathered.Run();
        },
        sign_ins, gathered));
  }
}

}  // namespace bro::spaces
