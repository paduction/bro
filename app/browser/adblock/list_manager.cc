#include "bro/browser/adblock/list_manager.h"

#include <tuple>
#include <utility>

#include "base/command_line.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/string_view_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "bro/adblock/cosmetic_rules.h"
#include "bro/adblock/mojom/adblock.mojom.h"
#include "bro/browser/adblock/filter_compiler_job.h"
#include "components/subresource_filter/content/browser/ruleset_service.h"
#include "components/subresource_filter/core/browser/ruleset_version.h"
#include "content/public/browser/render_process_host.h"
#include "ipc/ipc_channel_proxy.h"
#include "mojo/public/cpp/base/big_buffer.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "net/base/load_flags.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/fetch_api.mojom.h"

namespace bro::adblock {

namespace {

// Development: the mirror is a server of this Mac (scripts/adblock-e2e.py).
constexpr char kMirrorSwitch[] = "bro-adblock-mirror";

constexpr base::TimeDelta kFirstCheck = base::Minutes(3);
constexpr base::TimeDelta kFirstTestCheck = base::Seconds(5);
constexpr base::TimeDelta kRequestTimeout = base::Minutes(5);
// Indexing takes a second or two, in the background of a busy Mac.
constexpr base::TimeDelta kVerifyAfter = base::Minutes(5);

constexpr size_t kMaxUserFiltersSize = 1024 * 1024;
constexpr size_t kMaxRulesSize = 64 * 1024 * 1024;

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("bro_adblock_lists", R"(
      semantics {
        sender: "Bro ad blocker"
        description:
          "Downloads the ad blocker's filter lists from Bro's site when they "
          "changed, so that blocking stays up to date between versions."
        trigger:
          "A few minutes after start, then every 24 hours, or the button in "
          "Bro's settings."
        data:
          "None: plain requests for files that are the same for everyone, "
          "without cookies."
        destination: OTHER
      }
      policy {
        cookies_allowed: NO
        setting: "This feature cannot be disabled in settings."
        policy_exception_justification: "Not implemented yet."
      })");

std::optional<std::string_view> MirrorSwitch(std::string& value) {
  const base::CommandLine* command_line =
      base::CommandLine::ForCurrentProcess();
  if (!command_line->HasSwitch(kMirrorSwitch)) {
    return std::nullopt;
  }
  value = command_line->GetSwitchValueASCII(kMirrorSwitch);
  return value;
}

// `rules` in memory the renderers can map, but not write to.
base::ReadOnlySharedMemoryRegion ShareRules(std::string_view rules) {
  if (rules.empty()) {
    return base::ReadOnlySharedMemoryRegion();
  }
  base::MappedReadOnlyRegion memory =
      base::ReadOnlySharedMemoryRegion::Create(rules.size());
  if (!memory.IsValid()) {
    return base::ReadOnlySharedMemoryRegion();
  }
  memory.mapping.GetMemoryAsSpan<uint8_t>().copy_from(
      base::as_byte_span(rules));
  return std::move(memory.region);
}

bool HasCosmeticRules(std::string_view rules) {
  return !CosmeticRules(base::as_byte_span(rules)).IsEmpty();
}

// A copy: the sender could still write to the buffer's memory.
std::string CopyOf(const mojo_base::BigBuffer& buffer) {
  return std::string(
      base::as_string_view(base::span<const uint8_t>(buffer)));
}

std::vector<ListManifest::List> MissingLists(
    const ListStore& store,
    std::vector<ListManifest::List> lists) {
  std::erase_if(lists, [&](const ListManifest::List& list) {
    return store.ReadList(list).has_value();
  });
  return lists;
}

// All the lists, or none.
std::vector<mojom::FilterListPtr> ReadLists(
    const ListStore& store,
    const std::vector<ListManifest::List>& lists) {
  std::vector<mojom::FilterListPtr> texts;
  for (const ListManifest::List& list : lists) {
    const std::optional<std::string> text = store.ReadList(list);
    if (!text) {
      return {};
    }
    texts.push_back(mojom::FilterList::New(
        mojo_base::BigBuffer(base::as_byte_span(*text)), list.trackers()));
  }
  return texts;
}

}  // namespace

struct ListManager::Loaded {
  std::string bundled_version;
  StoredState state;
  base::ReadOnlySharedMemoryRegion lists_cosmetic;
  base::ReadOnlySharedMemoryRegion user_cosmetic;
};

struct ListManager::Compiled {
  StoredRules rules;
  base::ReadOnlySharedMemoryRegion cosmetic;
  uint32_t understood = 0;
  std::vector<uint32_t> rejected_lines;
};

ListManager::Status::Status() = default;
ListManager::Status::Status(const Status&) = default;
ListManager::Status::~Status() = default;

// static
ListManager& ListManager::Get() {
  static base::NoDestructor<ListManager> manager;
  return *manager;
}

ListManager::ListManager() = default;
ListManager::~ListManager() = default;

void ListManager::Start(subresource_filter::RulesetService* service,
                        const base::FilePath& user_data_dir,
                        const base::FilePath& bundled_dir) {
  service_ = service;
  bundled_dir_ = bundled_dir;
  store_.emplace(user_data_dir.AppendASCII("BroAdblock"));
  background_ = base::ThreadPool::CreateSequencedTaskRunner(
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN});
  background_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&ListManager::Load, *store_, bundled_dir_),
      base::BindOnce(&ListManager::OnLoaded, weak_factory_.GetWeakPtr()));
}

// static
ListManager::Loaded ListManager::Load(const ListStore& store,
                                      const base::FilePath& bundled_dir) {
  Loaded loaded;
  std::string version;
  if (base::PathExists(bundled_dir.AppendASCII("filters.dat")) &&
      base::ReadFileToString(bundled_dir.AppendASCII("VERSION"), &version)) {
    loaded.bundled_version =
        std::string(base::TrimWhitespaceASCII(version, base::TRIM_ALL));
  }
  loaded.state = store.LoadState();

  // The most recent of the downloaded lists and the app's; the latter too if
  // anything is wrong with the former. Versions are dates: they compare as
  // text.
  if (std::optional<StoredState::Lists>& lists = loaded.state.lists) {
    std::optional<std::string> cosmetic;
    if (lists->version > loaded.bundled_version &&
        store.ReadRules(lists->rules.network)) {
      cosmetic = store.ReadRules(lists->rules.cosmetic);
    }
    if (cosmetic && HasCosmeticRules(*cosmetic)) {
      loaded.lists_cosmetic = ShareRules(*cosmetic);
    }
    if (!loaded.lists_cosmetic.IsValid()) {
      lists.reset();
    }
  }
  // The user's rules; compiled again if anything is wrong with them.
  if (std::optional<StoredState::User>& user = loaded.state.user) {
    bool complete = user->rules.network.empty() ||
                    store.ReadRules(user->rules.network).has_value();
    if (complete && !user->rules.cosmetic.empty()) {
      const std::optional<std::string> cosmetic =
          store.ReadRules(user->rules.cosmetic);
      if (cosmetic) {
        loaded.user_cosmetic = ShareRules(*cosmetic);
      }
      complete = loaded.user_cosmetic.IsValid();
    }
    if (!complete) {
      user.reset();
    }
  }
  return loaded;
}

void ListManager::OnLoaded(Loaded loaded) {
  loaded_ = true;
  bundled_version_ = std::move(loaded.bundled_version);
  state_ = std::move(loaded.state);
  lists_cosmetic_ = std::move(loaded.lists_cosmetic);
  user_cosmetic_ = std::move(loaded.user_cosmetic);
  Publish();
  if (pending_user_filters_) {
    SetUserFilters(*std::exchange(pending_user_filters_, std::nullopt));
  }
}

void ListManager::StartUpdates(
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory) {
  if (url_loader_factory_ || !service_ || !url_loader_factory) {
    return;
  }
  url_loader_factory_ = std::move(url_loader_factory);
  std::string value;
  const std::optional<std::string_view> mirror = MirrorSwitch(value);
  mirror_ = MirrorUrl(mirror);
  check_timer_.Start(
      FROM_HERE,
      base::Time::Now() + (mirror ? kFirstTestCheck : kFirstCheck), this,
      &ListManager::CheckNow);
}

void ListManager::CheckNow() {
  if (checking_ || !loaded_ || !url_loader_factory_) {
    return;
  }
  checking_ = true;
  check_timer_.Stop();
  on_changed_.Notify();
  Fetch("manifest.json", kMaxManifestSize,
        base::BindOnce(&ListManager::OnManifest, weak_factory_.GetWeakPtr()));
}

void ListManager::Fetch(
    const std::string& path,
    size_t max_size,
    base::OnceCallback<void(std::optional<std::string>)> done) {
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = mirror_.Resolve(path);
  if (!request->url.is_valid()) {
    std::move(done).Run(std::nullopt);
    return;
  }
  request->load_flags = net::LOAD_BYPASS_CACHE | net::LOAD_DISABLE_CACHE;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  // Nowhere else than the mirror.
  request->redirect_mode = network::mojom::RedirectMode::kError;
  loader_ =
      network::SimpleURLLoader::Create(std::move(request), kTrafficAnnotation);
  loader_->SetTimeoutDuration(kRequestTimeout);
  loader_->DownloadToString(url_loader_factory_.get(), std::move(done),
                            max_size);
}

bool ListManager::IsWanted(const ListManifest& manifest) const {
  if (manifest.version <= bundled_version_ ||
      manifest.version == state_.rejected_version) {
    return false;
  }
  // The same version again if another Bro compiled it.
  return !state_.lists || manifest.version > state_.lists->version ||
         (manifest.version == state_.lists->version &&
          state_.lists->bundled_version != bundled_version_);
}

void ListManager::OnManifest(std::optional<std::string> body) {
  loader_.reset();
  std::optional<ListManifest> manifest;
  if (body) {
    manifest = ParseListManifest(*body);
  }
  if (!manifest) {
    FinishCheck(Check::kFailed);
    return;
  }
  if (!IsWanted(*manifest)) {
    FinishCheck(Check::kUpToDate);
    return;
  }
  manifest_ = *std::move(manifest);
  background_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&MissingLists, *store_, manifest_.lists),
      base::BindOnce(&ListManager::OnMissingLists,
                     weak_factory_.GetWeakPtr()));
}

void ListManager::OnMissingLists(std::vector<ListManifest::List> missing) {
  missing_ = std::move(missing);
  FetchNextList();
}

void ListManager::FetchNextList() {
  if (!missing_.empty()) {
    const ListManifest::List& list = missing_.back();
    Fetch(list.path, list.size,
          base::BindOnce(&ListManager::OnList, weak_factory_.GetWeakPtr()));
    return;
  }
  background_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&ReadLists, *store_, manifest_.lists),
      base::BindOnce(&ListManager::OnListsRead, weak_factory_.GetWeakPtr()));
}

void ListManager::OnList(std::optional<std::string> body) {
  loader_.reset();
  if (!body) {
    FinishCheck(Check::kFailed);
    return;
  }
  // Checks the size and the hash, then writes.
  background_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          [](const ListStore& store, const ListManifest::List& list,
             const std::string& text) { return store.WriteList(list, text); },
          *store_, missing_.back(), *std::move(body)),
      base::BindOnce(&ListManager::OnListWritten, weak_factory_.GetWeakPtr()));
}

void ListManager::OnListWritten(bool written) {
  if (!written) {
    FinishCheck(Check::kFailed);
    return;
  }
  missing_.pop_back();
  FetchNextList();
}

void ListManager::OnListsRead(std::vector<mojom::FilterListPtr> lists) {
  if (lists.empty()) {
    FinishCheck(Check::kFailed);
    return;
  }
  lists_job_ = std::make_unique<FilterCompilerJob>(
      std::move(lists), base::BindOnce(&ListManager::OnListsCompiled,
                                       weak_factory_.GetWeakPtr()));
}

void ListManager::OnListsCompiled(mojom::CompiledRulesPtr rules) {
  lists_job_.reset();
  if (!rules) {
    FinishCheck(Check::kFailed);
    return;
  }
  background_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&ListManager::Store, *store_, std::move(rules),
                     /*need_rules=*/true),
      base::BindOnce(&ListManager::OnListsStored, weak_factory_.GetWeakPtr()));
}

// static
std::optional<ListManager::Compiled> ListManager::Store(
    const ListStore& store,
    mojom::CompiledRulesPtr rules,
    bool need_rules) {
  if (rules->network.size() > kMaxRulesSize ||
      rules->cosmetic.size() > kMaxRulesSize) {
    return std::nullopt;
  }
  const std::string network = CopyOf(rules->network);
  std::string cosmetic = CopyOf(rules->cosmetic);
  if (!CosmeticRules(base::as_byte_span(cosmetic)).IsValid()) {
    return std::nullopt;
  }
  if (!HasCosmeticRules(cosmetic)) {
    cosmetic.clear();
  }
  if (need_rules && (network.empty() || cosmetic.empty())) {
    return std::nullopt;
  }
  const std::optional<std::string> network_hash = store.WriteRules(network);
  const std::optional<std::string> cosmetic_hash = store.WriteRules(cosmetic);
  if (!network_hash || !cosmetic_hash) {
    return std::nullopt;
  }
  Compiled compiled;
  compiled.rules = {*network_hash, *cosmetic_hash};
  compiled.cosmetic = ShareRules(cosmetic);
  if (!cosmetic.empty() && !compiled.cosmetic.IsValid()) {
    return std::nullopt;
  }
  compiled.understood = rules->understood;
  compiled.rejected_lines = std::move(rules->rejected_lines);
  return compiled;
}

void ListManager::OnListsStored(std::optional<Compiled> compiled) {
  if (!compiled) {
    FinishCheck(Check::kFailed);
    return;
  }
  StoredState::Lists& lists = state_.lists.emplace();
  lists.version = manifest_.version;
  lists.bundled_version = bundled_version_;
  for (const ListManifest::List& list : manifest_.lists) {
    lists.texts.push_back(list.sha256);
  }
  lists.rules = std::move(compiled->rules);
  lists_cosmetic_ = std::move(compiled->cosmetic);
  leave_out_user_network_rules_ = false;
  SaveState();
  Publish();
  FinishCheck(Check::kUpdated);
}

void ListManager::FinishCheck(Check result) {
  checking_ = false;
  last_check_ = result;
  manifest_ = ListManifest();
  missing_.clear();
  failures_ = result == Check::kFailed ? failures_ + 1 : 0;
  check_timer_.Start(FROM_HERE, base::Time::Now() + NextCheckDelay(failures_),
                     this, &ListManager::CheckNow);
  if (result == Check::kUpdated) {
    DeleteUnusedFiles();
  }
  on_changed_.Notify();
}

void ListManager::SetUserFilters(const std::string& text) {
  if (!service_) {
    return;
  }
  if (!loaded_) {
    pending_user_filters_ = text;
    return;
  }
  if (base::TrimWhitespaceASCII(text, base::TRIM_ALL).empty()) {
    user_job_.reset();
    compiling_hash_.clear();
    compile_failed_ = false;
    if (state_.user) {
      state_.user.reset();
      user_cosmetic_ = base::ReadOnlySharedMemoryRegion();
      leave_out_user_network_rules_ = false;
      SaveState();
      Publish();
    }
    on_changed_.Notify();
    return;
  }
  std::string hash = UserFiltersHash(text);
  if (compiling_hash_ == hash) {
    return;
  }
  // Another text being compiled is given up.
  user_job_.reset();
  compiling_hash_.clear();
  compile_failed_ = false;
  if (state_.user && state_.user->text == hash) {
    on_changed_.Notify();
    return;
  }
  if (text.size() > kMaxUserFiltersSize) {
    compile_failed_ = true;
    on_changed_.Notify();
    return;
  }
  compiling_hash_ = hash;
  user_job_ = std::make_unique<FilterCompilerJob>(
      text, base::BindOnce(&ListManager::OnUserFiltersCompiled,
                           weak_factory_.GetWeakPtr(), std::move(hash)));
  on_changed_.Notify();
}

void ListManager::OnUserFiltersCompiled(std::string hash,
                                        mojom::CompiledRulesPtr rules) {
  user_job_.reset();
  if (!rules) {
    OnUserFiltersStored(std::move(hash), std::nullopt);
    return;
  }
  background_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&ListManager::Store, *store_, std::move(rules),
                     /*need_rules=*/false),
      base::BindOnce(&ListManager::OnUserFiltersStored,
                     weak_factory_.GetWeakPtr(), std::move(hash)));
}

void ListManager::OnUserFiltersStored(std::string hash,
                                      std::optional<Compiled> compiled) {
  if (compiling_hash_ != hash) {
    return;  // The user changed them again meanwhile.
  }
  compiling_hash_.clear();
  compile_failed_ = !compiled;
  if (compiled) {
    StoredState::User& user = state_.user.emplace();
    user.text = std::move(hash);
    user.rules = std::move(compiled->rules);
    user.understood = compiled->understood;
    user.rejected_lines = std::move(compiled->rejected_lines);
    user_cosmetic_ = std::move(compiled->cosmetic);
    leave_out_user_network_rules_ = false;
    SaveState();
    Publish();
    DeleteUnusedFiles();
  }
  on_changed_.Notify();
}

void ListManager::Publish() {
  for (auto it = content::RenderProcessHost::AllHostsIterator(); !it.IsAtEnd();
       it.Advance()) {
    SendCosmeticRules(it.GetCurrentValue());
  }
  PublishNetworkRules();
}

bool ListManager::HasUserNetworkRules() const {
  return state_.user && !state_.user->rules.network.empty() &&
         !leave_out_user_network_rules_;
}

std::string ListManager::RulesetVersion() const {
  // The filter indexes a version once: it must change with the rules. The
  // app's alone keep the plain date (no need to index them again).
  std::string version = bundled_version_;
  if (state_.lists) {
    version = base::StrCat({state_.lists->version, "-",
                            state_.lists->rules.network.substr(0, 8)});
  }
  if (HasUserNetworkRules()) {
    version = base::StrCat(
        {version, "-mien-", state_.user->rules.network.substr(0, 16)});
  }
  return version;
}

void ListManager::PublishNetworkRules() {
  if (!state_.lists && bundled_version_.empty()) {
    return;  // A build without rules.
  }
  const std::string version = RulesetVersion();
  const base::FilePath base =
      state_.lists ? store_->RulesPath(state_.lists->rules.network)
                   : bundled_dir_.AppendASCII("filters.dat");
  if (!HasUserNetworkRules()) {
    PublishRuleset(version, base);
    return;
  }
  // Already indexed (Bro starts again): no file to make.
  const subresource_filter::IndexedRulesetVersion indexed =
      service_->GetMostRecentlyIndexedVersion();
  if (indexed.IsCurrentFormatVersion() && indexed.content_version == version) {
    return;
  }
  background_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          [](const ListStore& store, const base::FilePath& base,
             const std::string& added, const std::string& name) {
            return store.Combine(base, added, name);
          },
          *store_, base, state_.user->rules.network, version),
      base::BindOnce(&ListManager::PublishRuleset, weak_factory_.GetWeakPtr(),
                     version));
}

void ListManager::PublishRuleset(const std::string& version,
                                 base::FilePath path) {
  if (version != RulesetVersion()) {
    return;  // Others came meanwhile.
  }
  if (!path.empty()) {
    subresource_filter::UnindexedRulesetInfo info;
    info.content_version = version;
    info.ruleset_path = std::move(path);
    info.license_path = bundled_dir_.AppendASCII("LICENSE");
    // Nothing if this version is the one in use.
    service_->IndexAndStoreAndPublishRulesetIfNeeded(info);
  }
  verify_timer_.Start(FROM_HERE, kVerifyAfter, this,
                      &ListManager::VerifyIndexed);
}

void ListManager::VerifyIndexed() {
  const subresource_filter::IndexedRulesetVersion indexed =
      service_->GetMostRecentlyIndexedVersion();
  if (indexed.IsCurrentFormatVersion() &&
      indexed.content_version == RulesetVersion()) {
    return;
  }
  if (HasUserNetworkRules()) {
    leave_out_user_network_rules_ = true;
    Publish();
    return;
  }
  if (state_.lists) {
    state_.rejected_version = state_.lists->version;
    state_.lists.reset();
    lists_cosmetic_ = base::ReadOnlySharedMemoryRegion();
    leave_out_user_network_rules_ = false;
    SaveState();
    Publish();
    on_changed_.Notify();
  }
}

void ListManager::OnRenderProcessHostCreated(
    content::RenderProcessHost* host) {
  // A renderer without a message uses the app's rules.
  if (lists_cosmetic_.IsValid() || user_cosmetic_.IsValid()) {
    SendCosmeticRules(host);
  }
}

void ListManager::SendCosmeticRules(content::RenderProcessHost* host) {
  if (!host->GetChannel()) {
    return;
  }
  auto copy = [](const base::ReadOnlySharedMemoryRegion& region) {
    return region.IsValid() ? region.Duplicate()
                            : base::ReadOnlySharedMemoryRegion();
  };
  mojo::AssociatedRemote<mojom::CosmeticRulesReceiver> receiver;
  host->GetChannel()->GetRemoteAssociatedInterface(&receiver);
  receiver->SetCosmeticRules(copy(lists_cosmetic_), copy(user_cosmetic_));
}

void ListManager::SaveState() {
  background_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](const ListStore& store, const StoredState& state) {
            // Not written: the same work is done at the next start.
            std::ignore = store.SaveState(state);
          },
          *store_, state_));
}

void ListManager::DeleteUnusedFiles() {
  // Files being written are not in `state_` yet.
  if (checking_ || !compiling_hash_.empty()) {
    return;
  }
  background_->PostTask(
      FROM_HERE, base::BindOnce(
                     [](const ListStore& store, const StoredState& state,
                        const std::string& name) {
                       store.DeleteUnused(state, name);
                     },
                     *store_, state_, RulesetVersion()));
}

ListManager::Status ListManager::GetStatus() const {
  Status status;
  status.lists_time =
      ListVersionTime(state_.lists ? state_.lists->version : bundled_version_)
          .value_or(base::Time());
  status.checking = checking_;
  status.last_check = last_check_;
  status.compiling = !compiling_hash_.empty() || pending_user_filters_;
  status.compile_failed = compile_failed_;
  if (state_.user) {
    status.understood = state_.user->understood;
    status.rejected_lines = state_.user->rejected_lines;
  }
  return status;
}

base::CallbackListSubscription ListManager::RegisterOnChanged(
    base::RepeatingClosure cb) {
  return on_changed_.Add(std::move(cb));
}

}  // namespace bro::adblock
