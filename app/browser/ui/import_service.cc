#include "bro/browser/ui/import_service.h"

#include <algorithm>
#include <functional>
#include <iterator>
#include <memory>
#include <string_view>

#include "base/barrier_callback.h"
#include "base/barrier_closure.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/case_conversion.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "bro/browser/import/arc_archive.h"
#include "bro/browser/import/database_copy.h"
#include "bro/browser/import/zen_import.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/spaces/arc_import.h"
#include "bro/browser/spaces/browser_import.h"
#include "bro/browser/spaces/import_root.h"
#include "bro/browser/spaces/pinned_entries.h"
#include "bro/browser/ui/spaces_controller.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/password_manager/factories/profile_password_store_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/history/core/browser/url_row.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/password_manager/core/browser/password_form.h"
#include "components/password_manager/core/browser/password_store/password_store_interface.h"
#include "components/password_manager/core/browser/password_store/stored_credential.h"
#include "components/password_manager/core/browser/password_string.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_data.h"
#include "components/search_engines/template_url_service.h"
#include "content/public/browser/storage_partition.h"
#include "extensions/browser/extension_registry.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "net/cookies/canonical_cookie.h"
#include "net/cookies/cookie_access_result.h"
#include "net/cookies/cookie_constants.h"
#include "net/cookies/cookie_options.h"
#include "net/cookies/cookie_util.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"

namespace bro {

using importer::DataType;
using importer::ImportSource;
using importer::ReadStatus;
using importer::SourceKind;

namespace {

const void* const kUserDataKey = &kUserDataKey;

// Chromium forgets older visits (history::HistoryBackend).
constexpr base::TimeDelta kHistoryKept = base::Days(90);
// Visits given to the history at a time, between two steps of the progress.
constexpr size_t kVisitsAtOnce = 500;

ImportOutcome::Status StatusOf(ReadStatus status) {
  switch (status) {
    case ReadStatus::kOk:
      return ImportOutcome::Status::kDone;
    case ReadStatus::kMissing:
      return ImportOutcome::Status::kNothing;
    case ReadStatus::kDenied:
      return ImportOutcome::Status::kDenied;
    case ReadStatus::kUnreadable:
      return ImportOutcome::Status::kUnreadable;
    case ReadStatus::kLocked:
      return ImportOutcome::Status::kPrimaryPassword;
  }
}

bool IsMozilla(const ImportSource& source) {
  return source.kind == SourceKind::kFirefox ||
         source.kind == SourceKind::kZen;
}

// One status for the several profiles of a browser (Arc's): the best.
ReadStatus Best(ReadStatus a, ReadStatus b) {
  if (a == ReadStatus::kOk || b == ReadStatus::kOk) {
    return ReadStatus::kOk;
  }
  return a == ReadStatus::kMissing ? b : a;
}

// MARK: Reading, off the UI thread.

std::optional<SpacesController::ImportedSpaces> ReadSpaces(
    const ImportSource& source) {
  if (source.kind == SourceKind::kArc) {
    return SpacesController::ReadArcSpaces();
  }
  std::optional<spaces::ArcImport> zen =
      importer::ReadZenSpaces(source.profiles.front());
  if (!zen) {
    return std::nullopt;
  }
  // Their icons come with the first visit.
  return SpacesController::ImportedSpaces{*std::move(zen), {}};
}

importer::ImportedHistory ReadHistory(const ImportSource& source,
                                      const std::string& json) {
  const base::Time since = base::Time::Now() - kHistoryKept;
  importer::ImportedHistory result;
  switch (source.kind) {
    case SourceKind::kArc:
    case SourceKind::kChromium:
      for (const base::FilePath& profile : source.profiles) {
        importer::ImportedHistory one =
            importer::ReadChromiumHistory(profile, since);
        result.status = Best(result.status, one.status);
        std::ranges::move(one.visits, std::back_inserter(result.visits));
      }
      std::ranges::stable_sort(result.visits, std::ranges::greater(),
                               &importer::ImportedVisit::time);
      return result;
    case SourceKind::kFirefox:
    case SourceKind::kZen:
      return importer::ReadMozillaHistory(source.profiles.front(), since);
    case SourceKind::kSafari:
      return importer::ReadSafariHistory(source.profiles.front(), since);
    case SourceKind::kFile:
      return importer::ParseSafariHistoryJson(json, since);
  }
}

importer::ImportedLogins ReadLogins(
    const ImportSource& source,
    const std::optional<importer::SafeStorageKey>& key) {
  importer::ImportedLogins result;
  for (const base::FilePath& profile : source.profiles) {
    importer::ImportedLogins one = importer::ReadChromiumLogins(profile, *key);
    result.status = Best(result.status, one.status);
    result.ignored += one.ignored;
    result.undecrypted += one.undecrypted;
    std::ranges::move(one.logins, std::back_inserter(result.logins));
  }
  return result;
}

importer::ImportedSearchEngines ReadSearchEngines(const ImportSource& source) {
  importer::ImportedSearchEngines result;
  for (const base::FilePath& profile : source.profiles) {
    importer::ImportedSearchEngines one =
        importer::ReadChromiumSearchEngines(profile);
    result.status = Best(result.status, one.status);
    std::ranges::move(one.engines, std::back_inserter(result.engines));
  }
  return result;
}

importer::ImportedLogins ReadLoginsCsv(std::string csv) {
  importer::ImportedLogins result = importer::ParsePasswordsCsv(csv);
  importer::Wipe(csv);
  return result;
}

history::VisitSource VisitSourceOf(SourceKind kind) {
  switch (kind) {
    case SourceKind::kFirefox:
    case SourceKind::kZen:
      return history::SOURCE_FIREFOX_IMPORTED;
    case SourceKind::kSafari:
    case SourceKind::kFile:
      return history::SOURCE_SAFARI_IMPORTED;
    case SourceKind::kArc:
    case SourceKind::kChromium:
      return history::SOURCE_OS_MIGRATION_IMPORTED;
  }
}

// MARK: Bro's side.

password_manager::StoredCredential ToCredential(
    importer::ImportedLogin login) {
  password_manager::StoredCredential credential;
  credential.scheme =
      login.scheme >= 0 &&
              login.scheme <= static_cast<int>(
                                  password_manager::PasswordForm::Scheme::
                                      kMaxValue)
          ? static_cast<password_manager::PasswordForm::Scheme>(login.scheme)
          : password_manager::PasswordForm::Scheme::kHtml;
  credential.signon_realm = std::move(login.signon_realm);
  credential.url = std::move(login.url);
  credential.action = std::move(login.action);
  credential.username_element = std::move(login.username_element);
  credential.username_value = std::move(login.username);
  credential.password_element = std::move(login.password_element);
  credential.password_value =
      password_manager::PasswordString(std::move(login.password));
  credential.date_created =
      login.created.is_null() ? base::Time::Now() : login.created;
  credential.date_last_used = login.last_used;
  credential.date_password_modified = login.password_modified.is_null()
                                          ? credential.date_created
                                          : login.password_modified;
  credential.type = password_manager::PasswordForm::Type::kImported;
  credential.in_store = password_manager::PasswordForm::Store::kProfileStore;
  return credential;
}

// Null when Chromium would not take it (a damaged row).
std::unique_ptr<net::CanonicalCookie> ToCookie(
    const importer::ImportedCookie& cookie) {
  const bool for_domain = cookie.host_key.starts_with('.');
  const std::string host =
      for_domain ? cookie.host_key.substr(1) : cookie.host_key;
  const GURL url((cookie.secure || cookie.from_https ? "https://" : "http://") +
                 host + cookie.path);
  if (!url.is_valid()) {
    return nullptr;
  }
  net::CookieSameSite same_site = net::CookieSameSite::UNSPECIFIED;
  switch (cookie.same_site) {
    case 0:
      same_site = net::CookieSameSite::NO_RESTRICTION;
      break;
    case 1:
      same_site = net::CookieSameSite::LAX_MODE;
      break;
    case 2:
      same_site = net::CookieSameSite::STRICT_MODE;
      break;
    default:
      break;
  }
  net::CookiePriority priority = net::COOKIE_PRIORITY_DEFAULT;
  if (cookie.priority == net::COOKIE_PRIORITY_LOW) {
    priority = net::COOKIE_PRIORITY_LOW;
  } else if (cookie.priority == net::COOKIE_PRIORITY_HIGH) {
    priority = net::COOKIE_PRIORITY_HIGH;
  }
  // Made now: Chromium counts how long a cookie may live from there.
  const base::Time now = base::Time::Now();
  return net::CanonicalCookie::CreateSanitizedCookie(
      url, cookie.name, cookie.value, for_domain ? host : std::string(),
      cookie.path, now, cookie.expires, now, cookie.secure, cookie.http_only,
      same_site, priority, /*partition_key=*/std::nullopt,
      /*status=*/nullptr);
}

// The Space of Bro that has `name` (case aside), or empty.
std::string SpaceNamed(const SpacesController& controller,
                       const std::string& name) {
  const std::u16string folded = base::i18n::FoldCase(base::UTF8ToUTF16(name));
  for (const spaces::Space& space : controller.spaces()) {
    if (base::i18n::FoldCase(base::UTF8ToUTF16(space.name)) == folded) {
      return space.id;
    }
  }
  return std::string();
}

}  // namespace

struct ImportService::ReadBookmarksResult {
  ReadStatus status = ReadStatus::kMissing;
  spaces::PinnedTree tree;
  std::vector<spaces::SiteIcon> icons;
};

ImportService::ReadArchive::ReadArchive() = default;
ImportService::ReadArchive::ReadArchive(ReadArchive&&) = default;
ImportService::ReadArchive& ImportService::ReadArchive::operator=(
    ReadArchive&&) = default;
ImportService::ReadArchive::~ReadArchive() = default;

// static
ImportService* ImportService::Get(Profile* profile) {
  auto* service =
      static_cast<ImportService*>(profile->GetUserData(kUserDataKey));
  if (!service) {
    auto created = std::make_unique<ImportService>(profile);
    service = created.get();
    profile->SetUserData(kUserDataKey, std::move(created));
  }
  return service;
}

ImportService::ImportService(Profile* profile)
    : profile_(profile),
      reader_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE})) {}

ImportService::~ImportService() = default;

base::CallbackListSubscription ImportService::AddListener(
    base::RepeatingClosure changed) {
  return listeners_.Add(std::move(changed));
}

bool ImportService::Start(base::WeakPtr<SpacesController> controller,
                          ImportSource source,
                          std::vector<DataType> types) {
  // Arc can have Spaces and no profile to read.
  if (progress_ || types.empty() ||
      (source.profiles.empty() && source.kind != SourceKind::kArc)) {
    return false;
  }
  controller_ = std::move(controller);
  source_ = std::move(source);
  // In the order of DataType: the archive needs the Spaces.
  std::ranges::sort(types, std::ranges::greater());
  queue_.clear();
  for (DataType type : types) {
    queue_.push_back({type});
  }
  parts_.clear();
  part_ = 0;
  space_targets_.clear();
  report_.reset();
  progress_ = ImportProgress{.source = source_.name, .type = queue_.back().type};
  listeners_.Notify();

  reader_->PostTask(FROM_HERE,
                    base::BindOnce(&importer::DeleteOldDatabaseCopies));
  if (source_.kind != SourceKind::kFile) {
    report_.emplace().source = source_.name;
    Next();
    return true;
  }
  reader_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&importer::ReadExportedFiles, source_.profiles.front()),
      base::BindOnce(
          [](base::WeakPtr<ImportService> self, importer::ExportedFiles files) {
            if (!self) {
              return;
            }
            self->report_.emplace().source = self->source_.name;
            // Only what the file holds.
            std::erase_if(self->queue_, [&](const Job& job) {
              const DataType type = job.type;
              return (type == DataType::kBookmarks &&
                      files.bookmarks_html.empty()) ||
                     (type == DataType::kHistory &&
                      files.history_json.empty()) ||
                     (type == DataType::kPasswords &&
                      files.passwords_csv.empty());
            });
            self->files_ = std::move(files);
            self->Next();
          },
          weak_factory_.GetWeakPtr()));
  return true;
}

void ImportService::ClearReport() {
  if (!progress_ && report_) {
    report_.reset();
    listeners_.Notify();
  }
}

void ImportService::Next() {
  if (queue_.empty()) {
    // Nothing read stays in memory, the key first.
    key_.reset();
    files_.reset();
    visits_.clear();
    logins_ = importer::ImportedLogins();
    engines_loaded_ = {};
    parts_.clear();
    part_ = 0;
    progress_.reset();
    listeners_.Notify();
    return;
  }
  const DataType type = queue_.back().type;
  part_ = queue_.back().part;
  queue_.pop_back();
  progress_ = ImportProgress{.source = source_.name, .type = type};
  listeners_.Notify();
  switch (type) {
    case DataType::kSpaces:
      ImportSpaces();
      break;
    case DataType::kBookmarks:
      ImportBookmarks();
      break;
    case DataType::kArchive:
      ImportArchive();
      break;
    case DataType::kHistory:
      ImportHistory();
      break;
    case DataType::kPasswords:
      ImportPasswords();
      break;
    case DataType::kCookies:
      ImportCookies();
      break;
    case DataType::kExtensions:
      ImportExtensions();
      break;
    case DataType::kSearchEngines:
      ImportSearchEngines();
      break;
  }
}

void ImportService::Finish(ImportOutcome outcome) {
  // The parts of one kind of data make one line.
  if (!report_->outcomes.empty() &&
      report_->outcomes.back().type == outcome.type) {
    ImportOutcome& whole = report_->outcomes.back();
    if (outcome.status == ImportOutcome::Status::kDone ||
        whole.status == ImportOutcome::Status::kNothing) {
      whole.status = outcome.status;
    }
    whole.added += outcome.added;
    whole.already += outcome.already;
    whole.ignored += outcome.ignored;
    whole.not_sites += outcome.not_sites;
    whole.undecrypted += outcome.undecrypted;
    whole.partitioned |= outcome.partitioned;
    whole.containers |= outcome.containers;
  } else {
    report_->outcomes.push_back(outcome);
  }
  Next();
}

void ImportService::SplitByProfile(
    const std::map<std::string, std::string>& profiles) {
  if (profiles.empty()) {
    return;
  }
  parts_.push_back({source_, std::string()});
  parts_.front().source.profiles.clear();
  parts_.front().source.cookies_profile = 0;
  for (size_t i = 0; i < source_.profiles.size(); ++i) {
    const base::FilePath& folder = source_.profiles[i];
    if (auto it = profiles.find(folder.BaseName().value());
        it != profiles.end()) {
      Part part{source_, it->second};
      part.source.profiles = {folder};
      part.source.cookies_profile = 0;
      parts_.push_back(std::move(part));
      continue;
    }
    if (i == source_.cookies_profile) {
      parts_.front().source.cookies_profile =
          parts_.front().source.profiles.size();
    }
    parts_.front().source.profiles.push_back(folder);
  }
  std::vector<Job> split;
  for (const Job& job : queue_) {
    if (job.type == DataType::kHistory || job.type == DataType::kPasswords ||
        job.type == DataType::kCookies) {
      // The common one's first: the last here.
      for (size_t i = parts_.size() - 1; i > 0; --i) {
        split.push_back({job.type, i});
      }
      if (parts_.front().source.profiles.empty()) {
        continue;
      }
    }
    split.push_back(job);
  }
  queue_ = std::move(split);
}

Profile* ImportService::target() {
  return part_ < parts_.size() ? profiles::Get(profile_, parts_[part_].profile)
                               : profile_.get();
}

const ImportSource& ImportService::source() const {
  return part_ < parts_.size() ? parts_[part_].source : source_;
}

void ImportService::FinishWith(DataType type, ImportOutcome::Status status) {
  Finish({.type = type, .status = status});
}

void ImportService::SetProgress(size_t done, size_t total) {
  progress_->done = done;
  progress_->total = total;
  listeners_.Notify();
}

void ImportService::WithKey(DataType type, base::OnceClosure then) {
  if (!key_) {
    progress_->asking_key = true;
    listeners_.Notify();
    // On its own, and let go when Bro quits: macOS's window can stay open.
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE,
        {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
         base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
        base::BindOnce(&importer::AskSafeStorageKey, source_),
        base::BindOnce(
            [](base::WeakPtr<ImportService> self, DataType type,
               base::OnceClosure then, importer::SafeStorageAnswer answer) {
              if (!self) {
                return;
              }
              self->progress_->asking_key = false;
              self->key_ = std::move(answer);
              self->WithKey(type, std::move(then));
            },
            weak_factory_.GetWeakPtr(), type, std::move(then)));
    return;
  }
  switch (key_->answer) {
    case importer::KeyAnswer::kGiven:
      listeners_.Notify();
      std::move(then).Run();
      return;
    case importer::KeyAnswer::kRefused:
      FinishWith(type, ImportOutcome::Status::kKeyRefused);
      return;
    case importer::KeyAnswer::kNotFound:
      FinishWith(type, ImportOutcome::Status::kUnreadable);
      return;
  }
}

// MARK: Spaces, archive, bookmarks.

void ImportService::ImportSpaces() {
  reader_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&ReadSpaces, source_),
      base::BindOnce(
          [](base::WeakPtr<ImportService> self,
             std::optional<SpacesController::ImportedSpaces> read) {
            if (!self) {
              return;
            }
            if (!read || !self->controller_) {
              self->FinishWith(DataType::kSpaces,
                               ImportOutcome::Status::kUnreadable);
              return;
            }
            SpacesController::ArcImportResult result =
                self->controller_->AddImportedSpaces(*std::move(read));
            self->space_targets_ = std::move(result.targets);
            self->SplitByProfile(result.profiles);
            // Once the profiles are there.
            auto loaded = base::BarrierClosure(
                result.profiles.size() + 1,
                base::BindOnce(&ImportService::Finish, self,
                               ImportOutcome{.type = DataType::kSpaces,
                                             .added = result.spaces,
                                             .pinned = result.pinned,
                                             .favorites = result.favorites}));
            for (const auto& [folder, id] : result.profiles) {
              profiles::Load(self->profile_, id,
                             base::IgnoreArgs<Profile*>(loaded));
            }
            loaded.Run();
          },
          weak_factory_.GetWeakPtr()));
}

void ImportService::ImportArchive() {
  reader_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce([] {
        ReadArchive read;
        std::string json;
        const base::FilePath file = importer::ArcArchivePath();
        if (!base::PathExists(file)) {
          return read;
        }
        std::optional<std::vector<spaces::ArchivedTab>> tabs;
        if (base::ReadFileToString(file, &json)) {
          tabs = importer::ParseArcArchive(json);
        }
        read.status = tabs ? ReadStatus::kOk : ReadStatus::kUnreadable;
        if (!tabs) {
          return read;
        }
        read.tabs = *std::move(tabs);
        if (base::ReadFileToString(spaces::ArcSidebarPath(), &json)) {
          if (std::optional<spaces::ArcImport> arc =
                  spaces::ParseArcSidebar(json)) {
            for (size_t i = 0; i < arc->spaces.size(); ++i) {
              read.space_names[arc->source_ids[i]] = arc->spaces[i].name;
            }
          }
        }
        return read;
      }),
      base::BindOnce(&ImportService::OnArchiveRead,
                     weak_factory_.GetWeakPtr()));
}

void ImportService::OnArchiveRead(ReadArchive read) {
  if (read.status != ReadStatus::kOk) {
    FinishWith(DataType::kArchive, StatusOf(read.status));
    return;
  }
  for (spaces::ArchivedTab& tab : read.tabs) {
    // Its Space in Bro: the one just imported, else the one of that name;
    // else none (the first Space shows it).
    std::string space;
    if (auto target = space_targets_.find(tab.space_id);
        target != space_targets_.end()) {
      space = target->second;
    } else if (auto name = read.space_names.find(tab.space_id);
               name != read.space_names.end() && controller_) {
      space = SpaceNamed(*controller_, name->second);
    }
    tab.space_id = std::move(space);
  }
  ImportOutcome outcome{DataType::kArchive};
  outcome.added = spaces::MergeIntoArchive(profile_->GetPrefs(), read.tabs,
                                           &outcome.already);
  outcome.ignored = read.tabs.size() - outcome.added - outcome.already;
  Finish(outcome);
}

void ImportService::ImportBookmarks() {
  reader_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          [](const ImportSource& source, const std::string& html) {
            ReadBookmarksResult result;
            if (source.kind == SourceKind::kChromium ||
                source.kind == SourceKind::kSafari) {
              spaces::BookmarksImport read = spaces::ReadBookmarks(
                  {source.name, source.profiles.front(),
                   source.kind == SourceKind::kSafari});
              result.status = read.denied         ? ReadStatus::kDenied
                              : read.tree.empty() ? ReadStatus::kMissing
                                                  : ReadStatus::kOk;
              result.tree = std::move(read.tree);
              result.icons = std::move(read.icons);
              return result;
            }
            importer::ImportedBookmarks read =
                source.kind == SourceKind::kFile
                    ? importer::ParseBookmarksHtml(html)
                    : importer::ReadMozillaBookmarks(source.profiles.front());
            result.status = read.status;
            // Into the browser's folder: one level fewer.
            spaces::LimitFolderDepth(read.tree, spaces::kMaxFolderDepth - 1);
            result.tree = std::move(read.tree);
            return result;
          },
          source_, files_ ? std::move(files_->bookmarks_html) : std::string()),
      base::BindOnce(&ImportService::OnBookmarksRead,
                     weak_factory_.GetWeakPtr()));
}

void ImportService::OnBookmarksRead(ReadBookmarksResult read) {
  if (read.status != ReadStatus::kOk || !controller_) {
    FinishWith(DataType::kBookmarks, controller_
                                         ? StatusOf(read.status)
                                         : ImportOutcome::Status::kUnreadable);
    return;
  }
  ImportOutcome outcome{DataType::kBookmarks};
  const size_t sites = spaces::SiteUrls(read.tree).size();
  outcome.added = controller_->AddImportedBookmarks(
      source_.name, std::move(read.tree), std::move(read.icons));
  outcome.already = sites - std::min(sites, outcome.added);
  Finish(outcome);
}

// MARK: History.

history::HistoryService* ImportService::GetHistory() {
  return HistoryServiceFactory::GetForProfile(
      target(), ServiceAccessType::EXPLICIT_ACCESS);
}

void ImportService::ImportHistory() {
  reader_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&ReadHistory, source(),
                     files_ ? std::move(files_->history_json) : std::string()),
      base::BindOnce(&ImportService::OnHistoryRead,
                     weak_factory_.GetWeakPtr()));
}

void ImportService::OnHistoryRead(importer::ImportedHistory read) {
  if (read.status != ReadStatus::kOk || !GetHistory()) {
    FinishWith(DataType::kHistory, read.status != ReadStatus::kOk
                                       ? StatusOf(read.status)
                                       : ImportOutcome::Status::kUnreadable);
    return;
  }
  // What Bro has of these days, to add no visit twice.
  history::QueryOptions options;
  options.begin_time = base::Time::Now() - kHistoryKept - base::Days(1);
  options.duplicate_policy = history::QueryOptions::KEEP_ALL_DUPLICATES;
  GetHistory()->QueryHistory(
      std::u16string(), options,
      base::BindOnce(&ImportService::OnHistoryKnown,
                     weak_factory_.GetWeakPtr(), std::move(read)),
      &history_tracker_);
}

void ImportService::OnHistoryKnown(importer::ImportedHistory read,
                                   history::QueryResults known) {
  std::set<importer::VisitKey> keys;
  for (const history::URLResult& result : known) {
    keys.insert(importer::KeyOf(result.url(), result.visit_time()));
  }
  history_outcome_ = ImportOutcome{DataType::kHistory};
  visits_ = importer::NewVisits(std::move(read.visits), std::move(keys),
                                history_outcome_.already);
  history_outcome_.added = visits_.size();
  next_visit_ = 0;
  AddVisits();
}

void ImportService::AddVisits() {
  if (next_visit_ >= visits_.size() || !GetHistory()) {
    if (next_visit_ < visits_.size()) {
      history_outcome_.ignored = visits_.size() - next_visit_;
      history_outcome_.added = next_visit_;
    }
    visits_.clear();
    Finish(history_outcome_);
    return;
  }
  // The most recent first: a page Bro does not know takes the title and the
  // date of its first row.
  history::URLRows rows;
  const size_t end = std::min(visits_.size(), next_visit_ + kVisitsAtOnce);
  for (; next_visit_ < end; ++next_visit_) {
    const importer::ImportedVisit& visit = visits_[next_visit_];
    history::URLRow row(visit.url);
    row.set_title(visit.title);
    row.set_visit_count(visit.visit_count);
    row.set_typed_count(visit.typed_count);
    row.set_last_visit(visit.time);
    rows.push_back(std::move(row));
  }
  const GURL last = rows.back().url();
  GetHistory()->AddPagesWithDetails(rows, VisitSourceOf(source().kind));
  SetProgress(next_visit_, visits_.size());
  // Answered once these are written: the history does one thing at a time.
  GetHistory()->QueryURL(
      last,
      base::BindOnce(
          [](base::WeakPtr<ImportService> self, history::QueryURLResult) {
            if (self) {
              self->AddVisits();
            }
          },
          weak_factory_.GetWeakPtr()),
      &history_tracker_);
}

// MARK: Passwords.

void ImportService::ImportPasswords() {
  if (source().kind == SourceKind::kFile) {
    reader_->PostTaskAndReplyWithResult(
        FROM_HERE,
        base::BindOnce(&ReadLoginsCsv, std::move(files_->passwords_csv)),
        base::BindOnce(&ImportService::OnLoginsRead,
                       weak_factory_.GetWeakPtr()));
    return;
  }
  if (IsMozilla(source())) {
    reader_->PostTaskAndReplyWithResult(
        FROM_HERE,
        base::BindOnce(&importer::ReadMozillaLogins, source().profiles.front()),
        base::BindOnce(&ImportService::OnLoginsRead,
                       weak_factory_.GetWeakPtr()));
    return;
  }
  WithKey(DataType::kPasswords,
          base::BindOnce(
              [](base::WeakPtr<ImportService> self) {
                if (!self) {
                  return;
                }
                self->reader_->PostTaskAndReplyWithResult(
                    FROM_HERE,
                    base::BindOnce(&ReadLogins, self->source(), self->key_->key),
                    base::BindOnce(&ImportService::OnLoginsRead, self));
              },
              weak_factory_.GetWeakPtr()));
}

void ImportService::OnLoginsRead(importer::ImportedLogins read) {
  scoped_refptr<password_manager::PasswordStoreInterface> store =
      ProfilePasswordStoreFactory::GetForProfile(
          target(), ServiceAccessType::EXPLICIT_ACCESS);
  if (read.status != ReadStatus::kOk || !store) {
    FinishWith(DataType::kPasswords, read.status != ReadStatus::kOk
                                         ? StatusOf(read.status)
                                         : ImportOutcome::Status::kUnreadable);
    return;
  }
  logins_outcome_ = ImportOutcome{DataType::kPasswords};
  // A file's are of any kind: rows with a hole in them too.
  (source().kind == SourceKind::kFile ? logins_outcome_.ignored
                                     : logins_outcome_.not_sites) =
      read.ignored;
  logins_outcome_.undecrypted = read.undecrypted;
  logins_ = std::move(read);
  added_logins_.reset();
  store->GetAllLogins(weak_factory_.GetWeakPtr());
}

void ImportService::OnGetPasswordStoreResultsOrErrorFrom(
    password_manager::PasswordStoreInterface* store,
    base::expected<std::vector<password_manager::StoredCredential>,
                   password_manager::PasswordStoreBackendError>
        results_or_error) {
  if (!results_or_error.has_value()) {
    logins_ = importer::ImportedLogins();
    FinishWith(DataType::kPasswords, ImportOutcome::Status::kUnreadable);
    return;
  }
  // With the sites Bro never saves for, whose name is empty.
  std::set<importer::LoginKey> known;
  for (const password_manager::StoredCredential& credential :
       *results_or_error) {
    known.emplace(credential.signon_realm, credential.username_value);
  }
  if (added_logins_) {
    // The second time: which ones the store took.
    for (const importer::LoginKey& login : *added_logins_) {
      if (known.contains(login)) {
        ++logins_outcome_.added;
      } else {
        ++logins_outcome_.ignored;
      }
    }
    added_logins_.reset();
    Finish(logins_outcome_);
    return;
  }
  std::vector<importer::ImportedLogin> logins = importer::NewLogins(
      std::move(logins_.logins), known, logins_outcome_.already);
  logins_ = importer::ImportedLogins();
  if (logins.empty()) {
    Finish(logins_outcome_);
    return;
  }
  added_logins_.emplace();
  std::vector<password_manager::StoredCredential> credentials;
  for (importer::ImportedLogin& login : logins) {
    added_logins_->emplace(login.signon_realm, login.username);
    credentials.push_back(ToCredential(std::move(login)));
  }
  store->AddLogins(
      std::move(credentials),
      base::BindOnce(
          [](base::WeakPtr<ImportService> self,
             scoped_refptr<password_manager::PasswordStoreInterface> store) {
            if (self) {
              store->GetAllLogins(self);
            }
          },
          weak_factory_.GetWeakPtr(), base::WrapRefCounted(store)));
}

// MARK: Cookies.

void ImportService::ImportCookies() {
  if (IsMozilla(source())) {
    reader_->PostTaskAndReplyWithResult(
        FROM_HERE,
        base::BindOnce(&importer::ReadMozillaCookies, source().profiles.front()),
        base::BindOnce(&ImportService::OnCookiesRead,
                       weak_factory_.GetWeakPtr()));
    return;
  }
  WithKey(
      DataType::kCookies,
      base::BindOnce(
          [](base::WeakPtr<ImportService> self) {
            if (!self) {
              return;
            }
            self->reader_->PostTaskAndReplyWithResult(
                FROM_HERE,
                base::BindOnce(&importer::ReadChromiumCookies,
                               self->source().profiles.at(
                                   self->source().cookies_profile),
                               *self->key_->key),
                base::BindOnce(&ImportService::OnCookiesRead, self));
          },
          weak_factory_.GetWeakPtr()));
}

void ImportService::OnCookiesRead(importer::ImportedCookies read) {
  if (read.status != ReadStatus::kOk) {
    FinishWith(DataType::kCookies, StatusOf(read.status));
    return;
  }
  target()->GetDefaultStoragePartition()
      ->GetCookieManagerForBrowserProcess()
      ->GetAllCookies(mojo::WrapCallbackWithDropHandler(
          base::BindOnce(&ImportService::OnCookiesKnown,
                         weak_factory_.GetWeakPtr(), std::move(read)),
          // The network service crashed.
          base::BindOnce(&ImportService::FinishWith,
                         weak_factory_.GetWeakPtr(), DataType::kCookies,
                         ImportOutcome::Status::kUnreadable)));
}

void ImportService::OnCookiesKnown(
    importer::ImportedCookies read,
    const std::vector<net::CanonicalCookie>& known) {
  std::set<std::string> known_sites;
  for (const net::CanonicalCookie& cookie : known) {
    known_sites.insert(importer::CookieSite(cookie.Domain()));
  }
  // Counted in sites: that is what one signs in to.
  ImportOutcome outcome{DataType::kCookies};
  outcome.partitioned = read.partitioned;
  outcome.containers = read.containers;
  outcome.undecrypted = std::ranges::count_if(
      read.undecrypted_sites, [&](const std::string& site) {
        return !known_sites.contains(site);
      });
  std::vector<importer::ImportedCookie> added = importer::NewCookies(
      std::move(read.cookies), known_sites, outcome.already);
  auto set = base::BarrierCallback<std::pair<std::string, bool>>(
      added.size(), base::BindOnce(&ImportService::OnCookiesSet,
                                   weak_factory_.GetWeakPtr(), outcome));
  network::mojom::CookieManager* cookies =
      target()->GetDefaultStoragePartition()
          ->GetCookieManagerForBrowserProcess();
  for (const importer::ImportedCookie& imported : added) {
    const std::string site = importer::CookieSite(imported.host_key);
    std::unique_ptr<net::CanonicalCookie> cookie = ToCookie(imported);
    if (!cookie) {
      set.Run({site, false});
      continue;
    }
    cookies->SetCanonicalCookie(
        *cookie,
        net::cookie_util::SimulatedCookieSource(
            *cookie,
            imported.secure || imported.from_https ? "https" : "http"),
        net::CookieOptions::MakeAllInclusive(),
        mojo::WrapCallbackWithDropHandler(
            base::BindOnce(
                [](base::RepeatingCallback<void(std::pair<std::string, bool>)>
                       set,
                   std::string site, net::CookieAccessResult result) {
                  set.Run({std::move(site), result.status.IsInclude()});
                },
                set, site),
            base::BindOnce(set, std::make_pair(site, false))));
  }
}

void ImportService::OnCookiesSet(
    ImportOutcome outcome,
    std::vector<std::pair<std::string, bool>> set) {
  std::set<std::string> in;
  std::set<std::string> refused;
  for (auto& [site, accepted] : set) {
    (accepted ? in : refused).insert(std::move(site));
  }
  outcome.added = in.size();
  outcome.ignored = std::ranges::count_if(
      refused, [&](const std::string& site) { return !in.contains(site); });
  // Written now: they would be lost if Bro stopped abruptly.
  target()->GetDefaultStoragePartition()
      ->GetCookieManagerForBrowserProcess()
      ->FlushCookieStore(base::DoNothing());
  Finish(outcome);
}

// MARK: Search shortcuts.

void ImportService::ImportSearchEngines() {
  reader_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&ReadSearchEngines, source_),
      base::BindOnce(&ImportService::OnSearchEnginesRead,
                     weak_factory_.GetWeakPtr()));
}

void ImportService::OnSearchEnginesRead(importer::ImportedSearchEngines read) {
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile_);
  if (read.status != ReadStatus::kOk || !service) {
    FinishWith(DataType::kSearchEngines,
               read.status != ReadStatus::kOk
                   ? StatusOf(read.status)
                   : ImportOutcome::Status::kUnreadable);
    return;
  }
  if (!service->loaded()) {
    engines_loaded_ = service->RegisterOnLoadedCallback(
        base::BindOnce(&ImportService::OnSearchEnginesRead,
                       weak_factory_.GetWeakPtr(), std::move(read)));
    service->Load();
    return;
  }
  ImportOutcome outcome{DataType::kSearchEngines};
  if (read.engines.empty()) {
    outcome.status = ImportOutcome::Status::kNothing;
  }
  for (const importer::ImportedSearchEngine& engine : read.engines) {
    // As TemplateURLData writes them.
    const std::u16string keyword = base::i18n::ToLower(engine.keyword);
    if (service->GetTemplateURLForKeyword(keyword)) {
      ++outcome.already;
      continue;
    }
    // One more: the default engine stays what it is.
    TemplateURLData data;
    data.SetShortName(engine.name);
    data.SetKeyword(keyword);
    data.SetURL(engine.url);
    data.search_url_post_params = engine.post_params;
    data.input_encodings = engine.encodings;
    data.safe_for_autoreplace = false;
    data.is_active = TemplateURLData::ActiveStatus::kTrue;
    auto added = std::make_unique<TemplateURL>(data);
    if (added->url_ref().IsValid(service->search_terms_data()) &&
        added->url_ref().SupportsReplacement(service->search_terms_data()) &&
        service->Add(std::move(added))) {
      ++outcome.added;
    } else {
      ++outcome.ignored;
    }
  }
  Finish(outcome);
}

// MARK: Extensions.

void ImportService::ImportExtensions() {
  reader_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&importer::ReadChromiumExtensions,
                     source_.profiles.front()),
      base::BindOnce(&ImportService::OnExtensionsRead,
                     weak_factory_.GetWeakPtr()));
}

void ImportService::OnExtensionsRead(
    std::vector<importer::ImportableExtension> read) {
  ImportOutcome outcome{DataType::kExtensions};
  const extensions::ExtensionRegistry* registry =
      extensions::ExtensionRegistry::Get(profile_);
  const size_t found = read.size();
  std::erase_if(read, [&](const importer::ImportableExtension& extension) {
    return registry && registry->GetInstalledExtension(extension.id);
  });
  outcome.added = read.size();
  outcome.already = found - read.size();
  if (found == 0) {
    outcome.status = ImportOutcome::Status::kNothing;
  }
  report_->extensions = std::move(read);
  Finish(outcome);
}

// MARK: Development aid.

namespace {

void LogImportTest(Profile* profile) {
  ImportService* service = ImportService::Get(profile);
  if (service->progress() || !service->report()) {
    return;
  }
  for (const ImportOutcome& outcome : service->report()->outcomes) {
    LOG(ERROR) << "Bro import-test: type " << static_cast<int>(outcome.type)
               << " état " << static_cast<int>(outcome.status) << " ajoutés "
               << outcome.added << " déjà là " << outcome.already
               << " ignorés " << outcome.ignored << " sans site "
               << outcome.not_sites << " illisibles " << outcome.undecrypted
               << " partitionnés " << outcome.partitioned << " conteneurs "
               << outcome.containers << " épinglés "
               << outcome.pinned << " favoris " << outcome.favorites;
  }
  LOG(ERROR) << "Bro import-test: "
             << service->report()->extensions.size()
             << " extensions proposées, fini";
}

}  // namespace

void StartImportTest(base::WeakPtr<SpacesController> controller,
                     std::string name) {
  if (!spaces::IsImportRootFake()) {
    // Someone's real passwords are imported by the user only.
    LOG(ERROR) << "Bro import-test: --" << spaces::kImportRootSwitch
               << " manque";
    return;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<SpacesController> controller, std::string name) {
            base::ThreadPool::PostTaskAndReplyWithResult(
                FROM_HERE, {base::MayBlock()},
                base::BindOnce(&importer::DetectImportSources),
                base::BindOnce(
                    [](base::WeakPtr<SpacesController> controller,
                       const std::string& name,
                       std::vector<ImportSource> sources) {
                      if (!controller) {
                        return;
                      }
                      ImportService* service =
                          ImportService::Get(controller->profile());
                      for (ImportSource& source : sources) {
                        LOG(ERROR) << "Bro import-test: trouvé " << source.name;
                        if (!service->progress() && source.name == name) {
                          static base::NoDestructor<
                              base::CallbackListSubscription>
                              subscription;
                          *subscription = service->AddListener(
                              base::BindRepeating(&LogImportTest,
                                                  controller->profile()));
                          std::vector<DataType> types =
                              importer::TypesOf(source);
                          service->Start(controller, std::move(source),
                                         std::move(types));
                        }
                      }
                    },
                    controller, name));
          },
          std::move(controller), std::move(name)),
      base::Seconds(3));
}

}  // namespace bro
