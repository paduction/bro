#ifndef BRO_BROWSER_ADBLOCK_LIST_MANAGER_H_
#define BRO_BROWSER_ADBLOCK_LIST_MANAGER_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/callback_list.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/read_only_shared_memory_region.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/timer/wall_clock_timer.h"
#include "bro/adblock/mojom/adblock.mojom-forward.h"
#include "bro/browser/adblock/list_manifest.h"
#include "bro/browser/adblock/list_store.h"
#include "content/public/browser/render_process_host_creation_observer.h"
#include "url/gurl.h"

namespace base {
class SequencedTaskRunner;
}

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace subresource_filter {
class RulesetService;
}

namespace bro::adblock {

class FilterCompilerJob;

// Which filter rules Bro applies: the lists shipped in the app or, when they
// are more recent, those of the mirror on browith.me
// (docs/ANTIPUB-MIROIR.md), plus the user's own ("Mes filtres").
//
// The mirror's manifest is read a few minutes after start, then every day,
// without cookies or identifier. Lists that changed are downloaded, checked,
// compiled in a sandboxed process, and take effect on the pages loaded next:
// the network rules through Chromium's RulesetService, the cosmetic ones in
// read-only shared memory, sent to every renderer. Whatever goes wrong, the
// rules in use stay, the app's being always there.
//
// Lives on the UI thread, for the whole browser: with several profiles open,
// the user's rules are those of the last one to set them.
class ListManager : public content::RenderProcessHostCreationObserver {
 public:
  enum class Check { kNone, kUpToDate, kUpdated, kFailed };

  struct Status {
    Status();
    Status(const Status&);
    ~Status();
    // When the lists in use were made (null: no list).
    base::Time lists_time;
    bool checking = false;
    // The last check since Bro started.
    Check last_check = Check::kNone;
    // The user's rules: being compiled, not compiled (the last ones that
    // were stay in use), or how many are in use and the lines (from 1) Bro
    // did not understand.
    bool compiling = false;
    bool compile_failed = false;
    uint32_t understood = 0;
    std::vector<uint32_t> rejected_lines;
  };

  static ListManager& Get();

  ListManager(const ListManager&) = delete;
  ListManager& operator=(const ListManager&) = delete;

  // `bundled_dir` has the app's rules (filters.dat, VERSION, LICENSE).
  // `service` lives as long as the UI thread runs tasks.
  void Start(subresource_filter::RulesetService* service,
             const base::FilePath& user_data_dir,
             const base::FilePath& bundled_dir);
  // Starts the periodic check (once).
  void StartUpdates(
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory);
  void CheckNow();

  // The user's rules, one per line.
  void SetUserFilters(const std::string& text);

  Status GetStatus() const;
  base::CallbackListSubscription RegisterOnChanged(base::RepeatingClosure cb);

  // content::RenderProcessHostCreationObserver:
  void OnRenderProcessHostCreated(content::RenderProcessHost* host) override;

 private:
  friend class base::NoDestructor<ListManager>;

  // What a background task brings back.
  struct Loaded;
  struct Compiled;
  static Loaded Load(const ListStore& store, const base::FilePath& bundled_dir);
  static std::optional<Compiled> Store(const ListStore& store,
                                       mojom::CompiledRulesPtr rules,
                                       bool need_rules);

  ListManager();
  ~ListManager() override;

  void OnLoaded(Loaded loaded);

  // The check, step by step.
  bool IsWanted(const ListManifest& manifest) const;
  void Fetch(const std::string& path,
             size_t max_size,
             base::OnceCallback<void(std::optional<std::string>)> done);
  void OnManifest(std::optional<std::string> body);
  void OnMissingLists(std::vector<ListManifest::List> missing);
  void FetchNextList();
  void OnList(std::optional<std::string> body);
  void OnListWritten(bool written);
  void OnListsRead(std::vector<mojom::FilterListPtr> lists);
  void OnListsCompiled(mojom::CompiledRulesPtr rules);
  void OnListsStored(std::optional<Compiled> compiled);
  void FinishCheck(Check result);

  void OnUserFiltersCompiled(std::string hash, mojom::CompiledRulesPtr rules);
  void OnUserFiltersStored(std::string hash, std::optional<Compiled> compiled);

  // Puts `state_` in use: both kinds of rules.
  void Publish();
  void PublishNetworkRules();
  void PublishRuleset(const std::string& version, base::FilePath path);
  // Whether the subresource filter took the rules; otherwise leaves out the
  // user's, then the downloaded ones.
  void VerifyIndexed();
  // The content version the subresource filter knows the current rules by.
  std::string RulesetVersion() const;
  bool HasUserNetworkRules() const;
  void SendCosmeticRules(content::RenderProcessHost* host);

  void SaveState();
  void DeleteUnusedFiles();

  raw_ptr<subresource_filter::RulesetService, DisableDanglingPtrDetection>
      service_ = nullptr;
  scoped_refptr<base::SequencedTaskRunner> background_;
  std::optional<ListStore> store_;
  base::FilePath bundled_dir_;
  std::string bundled_version_;
  bool loaded_ = false;

  StoredState state_;
  // Invalid when there is nothing to send.
  base::ReadOnlySharedMemoryRegion lists_cosmetic_;
  base::ReadOnlySharedMemoryRegion user_cosmetic_;
  bool leave_out_user_network_rules_ = false;
  base::OneShotTimer verify_timer_;

  GURL mirror_;
  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  base::WallClockTimer check_timer_;
  bool checking_ = false;
  int failures_ = 0;
  Check last_check_ = Check::kNone;
  ListManifest manifest_;
  std::vector<ListManifest::List> missing_;
  std::unique_ptr<FilterCompilerJob> lists_job_;

  // The user's text set before the state was loaded, then the one being
  // compiled (its hash).
  std::optional<std::string> pending_user_filters_;
  std::string compiling_hash_;
  bool compile_failed_ = false;
  std::unique_ptr<FilterCompilerJob> user_job_;

  base::RepeatingClosureList on_changed_;
  base::WeakPtrFactory<ListManager> weak_factory_{this};
};

}  // namespace bro::adblock

#endif  // BRO_BROWSER_ADBLOCK_LIST_MANAGER_H_
