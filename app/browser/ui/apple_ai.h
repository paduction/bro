#ifndef BRO_BROWSER_UI_APPLE_AI_H_
#define BRO_BROWSER_UI_APPLE_AI_H_

#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"

class GURL;
class PrefService;

namespace base {
class FilePath;
}

// Apple's on-device model (macOS 26, Apple Intelligence), through bro-ai in
// the framework's Helpers (bro/browser/ai/bro_ai.swift): free, private,
// nothing to install nor any key. Each call runs the tool off the UI
// thread; answers come back on it.
namespace bro::ai {

// Whether the model can answer on this Mac: false before macOS 26, with
// Apple Intelligence off, or while its model downloads. `reason` then says
// why, for the user (ErrorText()).
using AvailabilityDone =
    base::OnceCallback<void(bool available, std::string reason)>;
void CheckAvailability(AvailabilityDone done);
// The last answer of CheckAvailability() (false before the first).
bool KnownAvailable();
// Whether the tool can run at all (macOS 26 or later).
bool IsSupported();

// A feature that needs no choice where the model answers: the user's choice
// for `pref` if they made one, else KnownAvailable().
bool IsFeatureOn(const PrefService* prefs, const char* pref);
// Runs `changed` when KnownAvailable() changes. The first call asks the model
// (once per run, a moment after the start).
base::CallbackListSubscription WatchAvailability(
    base::RepeatingClosure changed);

// The user's words for a failure of the model ("appleIntelligenceNotEnabled",
// "tooLong"…).
std::u16string ErrorText(const std::string& reason);

// A page's summary: 3 to 5 bullet points in Bro's language; or, with
// `error`, ErrorText().
using TextDone = base::OnceCallback<void(std::u16string text, bool error)>;
void Summarize(const std::u16string& title,
               const GURL& url,
               const std::string& text,
               TextDone done);

// The answer to the user's question, from the page's text alone, in Bro's
// language; `quote`: the passage it comes from, checked to be in the page
// (empty: the page does not say).
using AnswerDone = base::OnceCallback<
    void(std::u16string text, std::u16string quote, bool error)>;
void Ask(const std::u16string& title,
         const GURL& url,
         const std::string& text,
         const std::u16string& question,
         AnswerDone done);

// A clear name for a downloaded file, without its extension (empty: none
// found), from its text, its name and the page it comes from.
using NameDone = base::OnceCallback<void(std::string name)>;
void NameFile(const base::FilePath& path,
              const std::u16string& page_title,
              const GURL& page_url,
              NameDone done);

// Folders for tabs, as the model sorts them: their names and their tabs'
// ids (taken from `tabs`).
struct TabForFolders {
  int id;
  std::u16string title;
  std::string url;
};
struct FolderSuggestion {
  FolderSuggestion();
  FolderSuggestion(const FolderSuggestion&);
  FolderSuggestion& operator=(const FolderSuggestion&);
  ~FolderSuggestion();
  std::string name;
  std::vector<int> tab_ids;
  // The tabs that fit no folder ("Divers").
  bool other = false;
};
using FoldersDone =
    base::OnceCallback<void(std::vector<FolderSuggestion> folders,
                            std::u16string error)>;
void SuggestFolders(const std::vector<TabForFolders>& tabs, FoldersDone done);

// A link's page in 2 or 3 sentences, in Bro's language (empty: none).
using ShortTextDone = base::OnceCallback<void(std::u16string text)>;
void PreviewPage(const std::string& title,
                 const std::string& text,
                 ShortTextDone done);

// A tab's title in a few of its own words (checked: ai/title_cleaner.h), or
// empty.
void ShortenTitle(const std::u16string& title,
                  const std::string& site,
                  ShortTextDone done);

// What changed in a page watched, in a sentence, and whether it is what the
// user waits for (`interest`; empty: any change). `answered`: false when the
// model could not tell.
using ChangeDone =
    base::OnceCallback<void(bool answered, bool matches, std::u16string text)>;
void DescribeChange(const std::u16string& title,
                    const std::u16string& interest,
                    const std::string& before,
                    const std::string& after,
                    ChangeDone done);

}  // namespace bro::ai

#endif  // BRO_BROWSER_UI_APPLE_AI_H_
