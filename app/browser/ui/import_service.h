#ifndef BRO_BROWSER_UI_IMPORT_SERVICE_H_
#define BRO_BROWSER_UI_IMPORT_SERVICE_H_

#include <stddef.h>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/supports_user_data.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/sequenced_task_runner.h"
#include "base/types/expected.h"
#include "bro/browser/import/chromium_data.h"
#include "bro/browser/import/import_source.h"
#include "bro/browser/import/imported_data.h"
#include "bro/browser/import/merge_plan.h"
#include "bro/browser/import/mozilla_data.h"
#include "bro/browser/import/safari_data.h"
#include "bro/browser/import/safe_storage.h"
#include "bro/browser/spaces/archive.h"
#include "components/password_manager/core/browser/password_store/password_store_consumer.h"

class Profile;

namespace history {
class HistoryService;
class QueryResults;
}  // namespace history

namespace net {
class CanonicalCookie;
}

namespace bro {

class SpacesController;

// How the import of one kind of data ended.
struct ImportOutcome {
  enum class Status {
    kDone,
    kNothing,     // The browser has none.
    kDenied,      // macOS refused the file (Safari's).
    kKeyRefused,  // The user did not let Bro have the browser's key.
    kUnreadable,
    kPrimaryPassword,  // Firefox's passwords: the user chose one.
  };
  importer::DataType type;
  Status status = Status::kDone;
  size_t added = 0;
  // Bro had them.
  size_t already = 0;
  // Could not be imported (too old, refused by Chromium…).
  size_t ignored = 0;
  // Passwords of something else than a web site.
  size_t not_sites = 0;
  // Passwords, or sites for the cookies, encrypted with another key.
  size_t undecrypted = 0;
  // Cookies left in the other browser: ImportedCookies.
  bool partitioned = false;
  bool containers = false;
  // Spaces only: the sites that came with them.
  size_t pinned = 0;
  size_t favorites = 0;
};

struct ImportReport {
  std::string source;
  std::vector<ImportOutcome> outcomes;
  // The extensions Bro does not have: the user installs each.
  std::vector<importer::ImportableExtension> extensions;
};

struct ImportProgress {
  std::string source;
  importer::DataType type;
  // macOS's window is open, asking for the browser's key.
  bool asking_key = false;
  // 0: not counted.
  size_t done = 0;
  size_t total = 0;
};

// "Importer": reads what another browser keeps, off the UI thread
// (bro/browser/import), and gives it to this profile's services, one kind of
// data after the other. Importing again adds nothing twice. One import at a
// time; it goes on if its window closes. The browser's key is asked for once,
// and forgotten at the end.
class ImportService : public base::SupportsUserData::Data,
                      public password_manager::PasswordStoreConsumer {
 public:
  static ImportService* Get(Profile* profile);

  explicit ImportService(Profile* profile);
  ImportService(const ImportService&) = delete;
  ImportService& operator=(const ImportService&) = delete;
  ~ImportService() override;

  // The progress or the report changed.
  base::CallbackListSubscription AddListener(base::RepeatingClosure changed);

  // Imports `types` from `source`; its Spaces and bookmarks go to
  // `controller`'s. False when an import is running.
  bool Start(base::WeakPtr<SpacesController> controller,
             importer::ImportSource source,
             std::vector<importer::DataType> types);

  // While one runs.
  const std::optional<ImportProgress>& progress() const { return progress_; }
  // Of the last one, until the next or ClearReport().
  const std::optional<ImportReport>& report() const { return report_; }
  void ClearReport();

 private:
  struct ReadArchive {
    ReadArchive();
    ReadArchive(ReadArchive&&);
    ReadArchive& operator=(ReadArchive&&);
    ~ReadArchive();

    importer::ReadStatus status = importer::ReadStatus::kMissing;
    std::vector<spaces::ArchivedTab> tabs;
    // Arc's Spaces, their name by their id.
    std::map<std::string, std::string> space_names;
  };
  struct ReadBookmarksResult;

  // The next kind of data, or the end.
  void Next();
  void Finish(ImportOutcome outcome);
  void FinishWith(importer::DataType type, ImportOutcome::Status status);
  void SetProgress(size_t done, size_t total);
  // Runs `then` once the browser's key is known, or ends `type` without it.
  void WithKey(importer::DataType type, base::OnceClosure then);

  void ImportSpaces();
  void ImportArchive();
  void OnArchiveRead(ReadArchive read);
  void ImportBookmarks();
  void OnBookmarksRead(ReadBookmarksResult read);

  void ImportHistory();
  void OnHistoryRead(importer::ImportedHistory read);
  void OnHistoryKnown(importer::ImportedHistory read,
                      history::QueryResults known);
  // Adds the next visits, then waits for them to be written.
  void AddVisits();

  void ImportPasswords();
  void OnLoginsRead(importer::ImportedLogins read);
  // password_manager::PasswordStoreConsumer: Bro's passwords, before adding
  // and after.
  void OnGetPasswordStoreResultsOrErrorFrom(
      password_manager::PasswordStoreInterface* store,
      base::expected<std::vector<password_manager::StoredCredential>,
                     password_manager::PasswordStoreBackendError>
          results_or_error) override;

  void ImportCookies();
  void OnCookiesRead(importer::ImportedCookies read);
  void OnCookiesKnown(importer::ImportedCookies read,
                      const std::vector<net::CanonicalCookie>& known);
  // `set`: each cookie's site, and whether the cookie was accepted.
  void OnCookiesSet(ImportOutcome outcome,
                    std::vector<std::pair<std::string, bool>> set);

  void ImportSearchEngines();
  void OnSearchEnginesRead(importer::ImportedSearchEngines read);

  void ImportExtensions();
  void OnExtensionsRead(std::vector<importer::ImportableExtension> read);

  history::HistoryService* GetHistory();

  // Arc's profiles that are now Bro's (`profiles`: by folder) are imported
  // into them, one after the other; the rest into the common one.
  void SplitByProfile(const std::map<std::string, std::string>& profiles);
  // Where the kind of data being imported goes, and what it is read from.
  Profile* target();
  const importer::ImportSource& source() const;

  const raw_ptr<Profile> profile_;
  // The files are read one after the other.
  const scoped_refptr<base::SequencedTaskRunner> reader_;
  base::RepeatingClosureList listeners_;

  base::WeakPtr<SpacesController> controller_;
  importer::ImportSource source_;
  // Left to import, the next one last.
  struct Job {
    importer::DataType type;
    // In `parts_`.
    size_t part = 0;
  };
  std::vector<Job> queue_;
  // `source_`, or its profiles by where they go: the first part's go to
  // Bro's common profile.
  struct Part {
    importer::ImportSource source;
    std::string profile;
  };
  std::vector<Part> parts_;
  size_t part_ = 0;
  std::optional<ImportProgress> progress_;
  std::optional<ImportReport> report_;
  std::optional<importer::SafeStorageAnswer> key_;
  // A file's content.
  std::optional<importer::ExportedFiles> files_;
  // Arc's Spaces' ids, and the Bro Space each one went to.
  std::map<std::string, std::string> space_targets_;

  std::vector<importer::ImportedVisit> visits_;
  size_t next_visit_ = 0;
  ImportOutcome history_outcome_{importer::DataType::kHistory};

  importer::ImportedLogins logins_;
  // Given to the password store, to count the ones it took.
  std::optional<std::set<importer::LoginKey>> added_logins_;
  ImportOutcome logins_outcome_{importer::DataType::kPasswords};

  // Waiting for Bro's search engines.
  base::CallbackListSubscription engines_loaded_;

  base::CancelableTaskTracker history_tracker_;
  base::WeakPtrFactory<ImportService> weak_factory_{this};
};

// Development aid: --bro-import-test=NAME imports all Bro can from that
// browser after 3 s, and logs what came in (counts only). Only with
// --bro-import-root, from a made-up one.
void StartImportTest(base::WeakPtr<SpacesController> controller,
                     std::string name);

}  // namespace bro

#endif  // BRO_BROWSER_UI_IMPORT_SERVICE_H_
