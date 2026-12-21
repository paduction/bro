#include "bro/browser/ui/apple_ai.h"

#include <optional>
#include <utility>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/mac/mac_util.h"
#include "base/no_destructor.h"
#include "base/process/launch.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/values.h"
#include "bro/browser/ai/title_cleaner.h"
#include "bro/browser/ui/bro_strings.h"
#include "chrome/common/chrome_paths_internal.h"
#include "components/prefs/pref_service.h"
#include "url/gurl.h"

namespace bro::ai {

namespace {

bool& Available() {
  static bool available = false;
  return available;
}

base::RepeatingClosureList& AvailabilityWatchers() {
  static base::NoDestructor<base::RepeatingClosureList> watchers;
  return *watchers;
}

void SetAvailable(bool available) {
  if (Available() != available) {
    Available() = available;
    AvailabilityWatchers().Notify();
  }
}

base::FilePath ToolPath() {
  return chrome::GetFrameworkBundlePath().Append("Helpers").Append("bro-ai");
}

// Runs `bro-ai command [request]` (blocking: off the UI thread); its JSON
// answer, or {"error": …}.
base::DictValue RunTool(std::string command,
                        std::optional<base::DictValue> request) {
  base::CommandLine command_line(ToolPath());
  command_line.AppendArg(command);
  base::FilePath request_file;
  if (request) {
    std::optional<std::string> json = base::WriteJson(*request);
    if (!json || !base::CreateTemporaryFile(&request_file) ||
        !base::WriteFile(request_file, *json)) {
      return base::DictValue().Set("error", "request");
    }
    command_line.AppendArgPath(request_file);
  }
  std::string output;
  base::GetAppOutput(command_line, &output);
  if (!request_file.empty()) {
    base::DeleteFile(request_file);
  }
  std::optional<base::DictValue> answer = base::JSONReader::ReadDict(output, base::JSON_PARSE_RFC);
  return answer ? std::move(*answer)
                : base::DictValue().Set("error", "unavailable");
}

void RunToolAsync(std::string command,
                  std::optional<base::DictValue> request,
                  base::OnceCallback<void(base::DictValue)> done) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::WithBaseSyncPrimitives(),
       base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      base::BindOnce(&RunTool, std::move(command), std::move(request)),
      std::move(done));
}

const char* Language() {
  return IsFrench() ? "fr" : "en";
}

}  // namespace

FolderSuggestion::FolderSuggestion() = default;
FolderSuggestion::FolderSuggestion(const FolderSuggestion&) = default;
FolderSuggestion& FolderSuggestion::operator=(const FolderSuggestion&) =
    default;
FolderSuggestion::~FolderSuggestion() = default;

bool IsSupported() {
  return base::mac::MacOSMajorVersion() >= 26;
}

bool KnownAvailable() {
  return Available();
}

bool IsFeatureOn(const PrefService* prefs, const char* pref) {
  const PrefService::Preference* preference = prefs->FindPreference(pref);
  return preference && !preference->IsDefaultValue() ? prefs->GetBoolean(pref)
                                                     : KnownAvailable();
}

base::CallbackListSubscription WatchAvailability(
    base::RepeatingClosure changed) {
  static bool asked = false;
  if (!asked && IsSupported()) {
    asked = true;
    // Once the windows are up.
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&CheckAvailability,
                       base::BindOnce([](bool available, std::string reason) {
                       })),
        base::Seconds(8));
  }
  return AvailabilityWatchers().Add(std::move(changed));
}

void CheckAvailability(AvailabilityDone done) {
  if (!IsSupported()) {
    std::move(done).Run(false, "macOS");
    return;
  }
  RunToolAsync("availability", std::nullopt,
               base::BindOnce(
                   [](AvailabilityDone done, base::DictValue answer) {
                     const bool available =
                         answer.FindBool("available").value_or(false);
                     SetAvailable(available);
                     const std::string* reason = answer.FindString("reason");
                     std::move(done).Run(available,
                                         reason ? *reason : std::string());
                   },
                   std::move(done)));
}

std::u16string ErrorText(const std::string& reason) {
  if (reason == "appleIntelligenceNotEnabled" || reason == "unavailable") {
    return Tr(u"Activez Apple Intelligence : Réglages Système › Apple "
              u"Intelligence et Siri.");
  }
  if (reason == "deviceNotEligible") {
    return Tr(u"Ce Mac ne peut pas utiliser Apple Intelligence.");
  }
  if (reason == "modelNotReady") {
    return Tr(u"Apple Intelligence se prépare sur ce Mac. Réessayez dans "
              u"quelques minutes.");
  }
  if (reason == "macOS") {
    return Tr(u"Il faut macOS 26 ou plus récent.");
  }
  if (reason == "tooLong") {
    return Tr(u"La page est trop longue pour le modèle de ce Mac.");
  }
  if (reason == "refused") {
    return Tr(u"Apple Intelligence n’a pas voulu traiter cette page.");
  }
  if (reason == "language") {
    return Tr(u"Apple Intelligence ne connaît pas la langue de cette page.");
  }
  return Tr(u"Apple Intelligence n’a pas pu répondre.");
}

void Summarize(const std::u16string& title,
               const GURL& url,
               const std::string& text,
               TextDone done) {
  if (!IsSupported()) {
    std::move(done).Run(ErrorText("macOS"), true);
    return;
  }
  RunToolAsync(
      "summarize",
      base::DictValue()
          .Set("title", title)
          .Set("url", url.spec())
          .Set("text", text)
          .Set("lang", Language()),
      base::BindOnce(
          [](TextDone done, base::DictValue answer) {
            if (const std::string* summary = answer.FindString("text")) {
              SetAvailable(true);
              std::move(done).Run(base::UTF8ToUTF16(*summary), false);
              return;
            }
            const std::string* error = answer.FindString("error");
            std::move(done).Run(ErrorText(error ? *error : ""), true);
          },
          std::move(done)));
}

void Ask(const std::u16string& title,
         const GURL& url,
         const std::string& text,
         const std::u16string& question,
         AnswerDone done) {
  if (!IsSupported()) {
    std::move(done).Run(ErrorText("macOS"), u"", true);
    return;
  }
  RunToolAsync(
      "ask",
      base::DictValue()
          .Set("title", title)
          .Set("url", url.spec())
          .Set("text", text)
          .Set("question", question)
          .Set("lang", Language()),
      base::BindOnce(
          [](AnswerDone done, base::DictValue answer) {
            if (const std::string* reply = answer.FindString("text")) {
              SetAvailable(true);
              const std::string* quote = answer.FindString("quote");
              std::move(done).Run(base::UTF8ToUTF16(*reply),
                                  quote ? base::UTF8ToUTF16(*quote) : u"",
                                  false);
              return;
            }
            const std::string* error = answer.FindString("error");
            std::move(done).Run(ErrorText(error ? *error : ""), u"", true);
          },
          std::move(done)));
}

void NameFile(const base::FilePath& path,
              const std::u16string& page_title,
              const GURL& page_url,
              NameDone done) {
  if (!IsSupported()) {
    std::move(done).Run(std::string());
    return;
  }
  RunToolAsync("filename",
               base::DictValue()
                   .Set("path", path.value())
                   .Set("name", path.BaseName().RemoveFinalExtension().value())
                   .Set("title", page_title)
                   .Set("url", page_url.spec())
                   .Set("lang", Language()),
               base::BindOnce(
                   [](NameDone done, base::DictValue answer) {
                     const std::string* name = answer.FindString("name");
                     std::move(done).Run(name ? *name : std::string());
                   },
                   std::move(done)));
}

void SuggestFolders(const std::vector<TabForFolders>& tabs, FoldersDone done) {
  if (!IsSupported()) {
    std::move(done).Run({}, ErrorText("macOS"));
    return;
  }
  base::ListValue list;
  for (const TabForFolders& tab : tabs) {
    list.Append(base::DictValue()
                    .Set("id", tab.id)
                    .Set("title", tab.title)
                    .Set("url", tab.url));
  }
  RunToolAsync(
      "tidy",
      base::DictValue().Set("tabs", std::move(list)).Set("lang", Language()),
      base::BindOnce(
          [](FoldersDone done, base::DictValue answer) {
            const base::ListValue* folders = answer.FindList("folders");
            if (!folders) {
              const std::string* error = answer.FindString("error");
              // Not a page: the tabs' list is what did not fit.
              std::move(done).Run(
                  {}, error && *error == "tooLong"
                          ? Tr(u"Il y a trop d’onglets du jour pour les "
                               u"ranger en une fois.")
                          : ErrorText(error ? *error : ""));
              return;
            }
            SetAvailable(true);
            std::vector<FolderSuggestion> suggestions;
            for (const base::Value& value : *folders) {
              const base::DictValue* folder = value.GetIfDict();
              const std::string* name =
                  folder ? folder->FindString("name") : nullptr;
              const base::ListValue* ids =
                  folder ? folder->FindList("tabs") : nullptr;
              if (!name || !ids) {
                continue;
              }
              FolderSuggestion suggestion;
              suggestion.name = *name;
              suggestion.other = folder->FindBool("other").value_or(false);
              for (const base::Value& id : *ids) {
                if (id.is_int()) {
                  suggestion.tab_ids.push_back(id.GetInt());
                }
              }
              if (!suggestion.tab_ids.empty()) {
                suggestions.push_back(std::move(suggestion));
              }
            }
            std::move(done).Run(std::move(suggestions), u"");
          },
          std::move(done)));
}

void PreviewPage(const std::string& title,
                 const std::string& text,
                 ShortTextDone done) {
  if (!IsSupported()) {
    std::move(done).Run(u"");
    return;
  }
  RunToolAsync("preview",
               base::DictValue()
                   .Set("title", title)
                   .Set("text", text)
                   .Set("lang", Language()),
               base::BindOnce(
                   [](ShortTextDone done, base::DictValue answer) {
                     const std::string* summary = answer.FindString("text");
                     std::move(done).Run(
                         summary ? base::UTF8ToUTF16(*summary) : u"");
                   },
                   std::move(done)));
}

void ShortenTitle(const std::u16string& title,
                  const std::string& site,
                  ShortTextDone done) {
  if (!IsSupported()) {
    std::move(done).Run(u"");
    return;
  }
  RunToolAsync(
      "title", base::DictValue().Set("title", title).Set("site", site),
      base::BindOnce(
          [](std::u16string title, ShortTextDone done,
             base::DictValue answer) {
            const std::string* name = answer.FindString("title");
            std::move(done).Run(
                name ? CheckedShortTitle(base::UTF8ToUTF16(*name), title)
                     : u"");
          },
          title, std::move(done)));
}

void DescribeChange(const std::u16string& title,
                    const std::u16string& interest,
                    const std::string& before,
                    const std::string& after,
                    ChangeDone done) {
  if (!IsSupported()) {
    std::move(done).Run(false, false, u"");
    return;
  }
  RunToolAsync(
      "change",
      base::DictValue()
          .Set("title", title)
          .Set("interest", interest)
          .Set("before", before)
          .Set("after", after)
          .Set("lang", Language()),
      base::BindOnce(
          [](ChangeDone done, base::DictValue answer) {
            const std::optional<bool> matches = answer.FindBool("matches");
            const std::string* text = answer.FindString("text");
            std::move(done).Run(matches && text, matches.value_or(false),
                                text ? base::UTF8ToUTF16(*text) : u"");
          },
          std::move(done)));
}

}  // namespace bro::ai
