#include "bro/browser/ui/download_names.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/fixed_flat_set.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/supports_user_data.h"
#include "base/task/thread_pool.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/apple_ai.h"
#include "components/download/public/common/download_item.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/download_item_utils.h"
#include "content/public/browser/web_contents.h"

namespace bro {

namespace {

// Documents only: an installer's or an archive's name matters as it is.
constexpr auto kDocuments = base::MakeFixedFlatSet<std::string_view>({
    ".csv", ".gif", ".heic", ".jpeg", ".jpg", ".pdf", ".png", ".txt",
    ".webp",
});

// On the download while it lives: named once, kept only while it is alive.
class NamedDownload : public base::SupportsUserData::Data,
                      public download::DownloadItem::Observer {
 public:
  explicit NamedDownload(download::DownloadItem* item) : item_(item) {
    observation_.Observe(item);
  }

  static bool Has(download::DownloadItem* item) {
    return item->GetUserData(&kKey);
  }

  static void Start(download::DownloadItem* item) {
    auto data = std::make_unique<NamedDownload>(item);
    NamedDownload* named = data.get();
    item->SetUserData(&kKey, std::move(data));
    content::WebContents* contents =
        content::DownloadItemUtils::GetWebContents(item);
    const GURL page =
        item->GetTabUrl().is_valid() ? item->GetTabUrl() : item->GetURL();
    ai::NameFile(item->GetTargetFilePath(),
                 contents ? contents->GetTitle() : std::u16string(), page,
                 base::BindOnce(&NamedDownload::Found,
                                named->weak_factory_.GetWeakPtr()));
  }

  // download::DownloadItem::Observer:
  void OnDownloadDestroyed(download::DownloadItem* item) override {
    observation_.Reset();
    item_ = nullptr;
  }

 private:
  static constexpr char kKey = 0;

  void Found(std::string name) {
    name_ = std::move(name);
    Rename();
  }

  // A file of that name is there already: "Name 2", "Name 3"…
  void Rename() {
    if (name_.empty() || !item_ || item_->GetFileExternallyRemoved() ||
        item_->GetState() != download::DownloadItem::COMPLETE) {
      return;
    }
    const std::string name =
        try_ == 1 ? name_ : name_ + " " + base::NumberToString(try_);
    item_->Rename(
        base::FilePath(name).AddExtensionASCII(
            item_->GetTargetFilePath().FinalExtension()),
        base::BindOnce(
            [](base::WeakPtr<NamedDownload> self,
               download::DownloadItem::DownloadRenameResult result) {
              if (self &&
                  result ==
                      download::DownloadItem::FAILURE_NAME_CONFLICT &&
                  ++self->try_ < 10) {
                self->Rename();
              }
            },
            weak_factory_.GetWeakPtr()));
  }

  raw_ptr<download::DownloadItem> item_;
  std::string name_;
  int try_ = 1;
  base::ScopedObservation<download::DownloadItem,
                          download::DownloadItem::Observer>
      observation_{this};
  base::WeakPtrFactory<NamedDownload> weak_factory_{this};
};

}  // namespace

bool IsUnclearFileName(std::string_view name) {
  static constexpr auto kEmptyWords = base::MakeFixedFlatSet<std::string_view>({
      "attachment", "capture",    "copie",       "copy",     "download",
      "doc",        "document",   "documents",   "export",   "fichier",
      "file",       "final",      "image",       "img",      "photo",
      "piece",      "piecejointe", "pdf",        "print",    "scan",
      "scanned",    "screenshot", "telechargement", "temp",  "unnamed",
      "untitled",   "version",
  });
  // Words of letters alone: "a3f9c0e1" or "F-88213" say nothing.
  int words = 0;
  std::string word;
  bool mixed = false;
  auto flush = [&] {
    if (word.size() >= 3 && !mixed && !kEmptyWords.contains(word)) {
      ++words;
    }
    word.clear();
    mixed = false;
  };
  for (const char c : name) {
    if (base::IsAsciiAlpha(c) || static_cast<unsigned char>(c) >= 0x80) {
      word += base::ToLowerASCII(c);
    } else if (base::IsAsciiDigit(c)) {
      // "2026facture" is a word; an id mixes them more than once.
      if (!word.empty()) {
        mixed = true;
      }
    } else {
      flush();
    }
  }
  flush();
  return words == 0;
}

void MaybeNameDownload(const PrefService* prefs, download::DownloadItem* item) {
  if (!prefs->GetBoolean(spaces::kAiFileNamesPref) || !ai::IsSupported() ||
      item->GetState() != download::DownloadItem::COMPLETE ||
      item->IsDangerous() || item->IsSavePackageDownload() ||
      // A name the user typed in the save panel stays.
      item->GetTargetDisposition() !=
          download::DownloadItem::TARGET_DISPOSITION_OVERWRITE ||
      NamedDownload::Has(item)) {
    return;
  }
  const base::FilePath path = item->GetTargetFilePath();
  if (!kDocuments.contains(base::ToLowerASCII(path.FinalExtension())) ||
      !IsUnclearFileName(path.BaseName().RemoveFinalExtension().value())) {
    return;
  }
  NamedDownload::Start(item);
}

}  // namespace bro
