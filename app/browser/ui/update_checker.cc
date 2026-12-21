#include "bro/browser/ui/update_checker.h"

#include <CoreFoundation/CoreFoundation.h>

#include <utility>
#include <vector>

#include "base/apple/foundation_util.h"
#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/sys_string_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/sparkle_updater.h"
#include "chrome/browser/browser_process.h"
#include "net/base/load_flags.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/data_decoder/public/cpp/data_decoder.h"
#include "services/data_decoder/public/cpp/safe_xml_parser.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"

namespace bro {

namespace {

// Bro's update feed (site/deploy.sh writes it with each DMG).
constexpr char kFeedUrl[] = "https://browith.me/download/appcast.xml";

constexpr base::TimeDelta kFirstCheck = base::Seconds(30);
constexpr base::TimeDelta kCheckEvery = base::Hours(24);
constexpr size_t kMaxFeedSize = 1024 * 1024;

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("bro_update_check", R"(
      semantics {
        sender: "Bro update check"
        description:
          "Reads Bro's update feed to tell the user a newer Bro exists."
        trigger: "30 seconds after start, then every 24 hours."
        data: "None: a plain request for the feed, without cookies."
        destination: OTHER
      }
      policy {
        cookies_allowed: NO
        setting:
          "Bro's settings, Updates: 'check for new versions automatically'."
        policy_exception_justification: "Not implemented yet."
      })");

// "sparkle:version" or "version" (depending on how the namespace came out).
bool HasTag(const base::Value& element, const std::string& name) {
  return data_decoder::IsXmlElementNamed(element, "sparkle:" + name) ||
         data_decoder::IsXmlElementNamed(element, name);
}

std::string ChildText(const base::Value& element, const std::string& name) {
  const base::ListValue* children =
      data_decoder::GetXmlElementChildren(element);
  if (!children) {
    return std::string();
  }
  for (const base::Value& child : *children) {
    std::string text;
    if (HasTag(child, name) && data_decoder::GetXmlElementText(child, &text)) {
      return text;
    }
  }
  return std::string();
}

// The item's description in `language`, else the first one.
std::string Description(const base::Value& item, std::string_view language) {
  const base::ListValue* children = data_decoder::GetXmlElementChildren(item);
  if (!children) {
    return std::string();
  }
  std::string first;
  for (const base::Value& child : *children) {
    std::string text;
    if (!HasTag(child, "description") ||
        !data_decoder::GetXmlElementText(child, &text)) {
      continue;
    }
    if (base::StartsWith(
            data_decoder::GetXmlElementAttribute(child, "xml:lang"),
            language)) {
      return text;
    }
    if (first.empty()) {
      first = std::move(text);
    }
  }
  return first;
}

}  // namespace

// static
UpdateChecker& UpdateChecker::Get() {
  static base::NoDestructor<UpdateChecker> checker;
  return *checker;
}

UpdateChecker::UpdateChecker() = default;
UpdateChecker::~UpdateChecker() = default;

// static
bool UpdateChecker::IsConfigured() {
  return FeedUrl().is_valid() && CurrentVersion().IsValid();
}

// static
base::Version UpdateChecker::CurrentVersion() {
  const base::CommandLine* command_line =
      base::CommandLine::ForCurrentProcess();
  if (command_line->HasSwitch("bro-update-version")) {
    return base::Version(
        command_line->GetSwitchValueASCII("bro-update-version"));
  }
  CFStringRef version = base::apple::CFCast<CFStringRef>(
      CFBundleGetValueForInfoDictionaryKey(CFBundleGetMainBundle(),
                                           CFSTR("BroVersion")));
  return version ? base::Version(base::SysCFStringRefToUTF8(version))
                 : base::Version();
}

// static
std::string UpdateChecker::VersionLabel(const base::Version& version) {
  std::vector<std::string> parts;
  for (uint32_t component : version.components()) {
    if (parts.size() < 3) {
      parts.push_back(base::NumberToString(component));
    }
  }
  return base::JoinString(parts, ".");
}

// static
GURL UpdateChecker::FeedUrl() {
  const base::CommandLine* command_line =
      base::CommandLine::ForCurrentProcess();
  if (command_line->HasSwitch("bro-update-feed")) {
    return GURL(command_line->GetSwitchValueASCII("bro-update-feed"));
  }
  return GURL(kFeedUrl);
}

void UpdateChecker::Start() {
  if (started_ || !IsConfigured()) {
    return;
  }
  started_ = true;
  // Never destroyed (base::NoDestructor).
  SetAboutUpdateHandler(
      base::BindRepeating(&UpdateChecker::ForAbout, base::Unretained(this)));
  SparkleUpdater::Create(
      FeedUrl(),
      {.ready = base::BindRepeating(&UpdateChecker::OnSparkleReady,
                                    weak_factory_.GetWeakPtr()),
       .failed = base::BindRepeating(&UpdateChecker::OnSparkleFailed,
                                     weak_factory_.GetWeakPtr())},
      base::BindOnce(&UpdateChecker::OnSparkle, weak_factory_.GetWeakPtr()));
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<UpdateChecker> self) {
            if (self && self->automatic_) {
              self->CheckNow();
            }
          },
          weak_factory_.GetWeakPtr()),
      kFirstCheck);
  timer_.Start(FROM_HERE, kCheckEvery,
               base::BindRepeating(
                   [](base::WeakPtr<UpdateChecker> self) {
                     if (self && self->automatic_) {
                       self->CheckNow();
                     }
                   },
                   weak_factory_.GetWeakPtr()));
}

void UpdateChecker::SetAutomatic(bool automatic) {
  automatic_ = automatic;
  if (sparkle_) {
    sparkle_->SetAutomatic(automatic);
  }
}

void UpdateChecker::OnSparkle(std::unique_ptr<SparkleUpdater> sparkle) {
  sparkle_ = std::move(sparkle);
  if (!sparkle_) {
    return;
  }
  sparkle_->SetAutomatic(automatic_);
  // A version found before Sparkle was there.
  if (update_ && !update_->ready) {
    sparkle_->CheckInBackground();
  }
}

void UpdateChecker::OnSparkleReady(const std::string& version,
                                   const std::string& label,
                                   const std::string& description,
                                   int64_t size) {
  const base::Version parsed(version);
  if (!update_ || (parsed.IsValid() && parsed != update_->version)) {
    // Found by Sparkle's own check.
    if (!parsed.IsValid()) {
      return;
    }
    update_ = Update{parsed, label.empty() ? VersionLabel(parsed) : label,
                     GURL("https://browith.me/download/"),
                     NotesFromDescription(description), size};
  }
  update_->ready = true;
  on_changed_.Notify();
}

void UpdateChecker::OnSparkleFailed() {
  sparkle_failed_ = true;
  on_changed_.Notify();
}

bool UpdateChecker::ShouldNotify() const {
  return update_ && !dismissed() && (update_->ready || !installs());
}

void UpdateChecker::InstallNow() {
  if (sparkle_ && sparkle_->ready()) {
    sparkle_->InstallNow();
  }
}

void UpdateChecker::CheckNow(base::OnceCallback<void(bool)> done) {
  const GURL feed = FeedUrl();
  if (!IsConfigured() || loader_ || !g_browser_process) {
    if (done) {
      std::move(done).Run(update_.has_value());
    }
    return;
  }
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = feed;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->load_flags = net::LOAD_BYPASS_CACHE | net::LOAD_DISABLE_CACHE;
  loader_ = network::SimpleURLLoader::Create(std::move(request),
                                             kTrafficAnnotation);
  loader_->DownloadToString(
      g_browser_process->shared_url_loader_factory().get(),
      base::BindOnce(&UpdateChecker::OnFeed, weak_factory_.GetWeakPtr(),
                     std::move(done)),
      kMaxFeedSize);
}

void UpdateChecker::OnFeed(base::OnceCallback<void(bool)> done,
                           std::optional<std::string> body) {
  loader_.reset();
  feed_failed_ = !body;
  if (!body) {
    if (done) {
      std::move(done).Run(update_.has_value());
    }
    return;
  }
  // The feed comes from the network: parsed out of process.
  data_decoder::DataDecoder::ParseXmlIsolated(
      *body, data_decoder::mojom::XmlParser::WhitespaceBehavior::kIgnore,
      base::BindOnce(
          [](base::WeakPtr<UpdateChecker> self,
             base::OnceCallback<void(bool)> done, std::string language,
             data_decoder::DataDecoder::ValueOrError result) {
            if (!self) {
              return;
            }
            self->OnParsed(std::move(done),
                           result.has_value()
                               ? NewestInFeed(*result, language)
                               : std::nullopt);
          },
          weak_factory_.GetWeakPtr(), std::move(done),
          std::string(IsFrench() ? "fr" : "en")));
}

// static
std::optional<UpdateChecker::Update> UpdateChecker::NewestInFeed(
    const base::Value& feed,
    std::string_view language) {
  const base::Value* channel =
      data_decoder::FindXmlElementPath(feed, {"rss", "channel"}, nullptr);
  std::vector<const base::Value*> items;
  if (!channel ||
      !data_decoder::GetAllXmlElementChildrenWithTag(*channel, "item",
                                                     &items)) {
    return std::nullopt;
  }
  std::optional<Update> newest;
  for (const base::Value* item : items) {
    const base::Value* enclosure =
        data_decoder::GetXmlElementChildWithTag(*item, "enclosure");
    std::string version = ChildText(*item, "version");
    std::string label = ChildText(*item, "shortVersionString");
    std::string download;
    if (enclosure) {
      if (version.empty()) {
        version = data_decoder::GetXmlElementAttribute(*enclosure,
                                                       "sparkle:version");
      }
      if (label.empty()) {
        label = data_decoder::GetXmlElementAttribute(
            *enclosure, "sparkle:shortVersionString");
      }
      download = data_decoder::GetXmlElementAttribute(*enclosure, "url");
    }
    const base::Version parsed(version);
    std::string link = ChildText(*item, "link");
    const GURL page(link.empty() ? download : link);
    if (!parsed.IsValid() || !page.is_valid() ||
        !page.SchemeIsHTTPOrHTTPS()) {
      continue;
    }
    if (!newest || parsed > newest->version) {
      int64_t size = 0;
      if (enclosure) {
        base::StringToInt64(
            data_decoder::GetXmlElementAttribute(*enclosure, "length"), &size);
      }
      newest = Update{parsed, label.empty() ? version : label, page,
                      NotesFromDescription(Description(*item, language)),
                      size};
    }
  }
  return newest;
}

// static
std::vector<std::string> UpdateChecker::NotesFromDescription(
    std::string html) {
  // One line per list item or paragraph, tags dropped.
  for (const char* tag : {"<li", "<p", "<br"}) {
    base::ReplaceSubstringsAfterOffset(&html, 0, tag,
                                       std::string("\n") + tag);
  }
  std::string text;
  bool in_tag = false;
  for (char c : html) {
    if (c == '<') {
      in_tag = true;
    } else if (c == '>') {
      in_tag = false;
    } else if (!in_tag) {
      text += c;
    }
  }
  std::vector<std::string> notes;
  for (std::string& line : base::SplitString(
           text, "\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    base::ReplaceSubstringsAfterOffset(&line, 0, "&amp;", "&");
    if (notes.size() < 4) {
      notes.push_back(std::move(line));
    }
  }
  return notes;
}

void UpdateChecker::OnParsed(base::OnceCallback<void(bool)> done,
                             std::optional<Update> newest) {
  last_checked_ = base::Time::Now();
  const base::Version current = CurrentVersion();
  std::optional<Update> update;
  if (newest && newest->version > current) {
    update = std::move(newest);
    // Already downloaded: still ready.
    if (update_ && update_->ready && update_->version == update->version) {
      update->ready = true;
    }
  } else if (update_ && update_->ready) {
    // Downloaded, whatever the feed says now (unreachable…).
    update = update_;
  }
  const bool changed =
      update.has_value() != update_.has_value() ||
      (update && update->version != update_->version);
  update_ = std::move(update);
  // Sparkle downloads it, and the card comes once it is ready.
  if (update_ && !update_->ready && installs()) {
    sparkle_->CheckInBackground();
  }
  if (changed) {
    on_changed_.Notify();
  }
  if (done) {
    std::move(done).Run(update_.has_value());
  }
}

void UpdateChecker::CheckByHand() {
  CheckNow(base::BindOnce(
      [](base::WeakPtr<UpdateChecker> self, bool found) {
        if (self) {
          self->on_checked_by_hand_.Notify(found);
        }
      },
      weak_factory_.GetWeakPtr()));
}

base::CallbackListSubscription UpdateChecker::RegisterOnCheckedByHand(
    base::RepeatingCallback<void(bool)> cb) {
  return on_checked_by_hand_.Add(std::move(cb));
}

void UpdateChecker::Dismiss() {
  if (update_) {
    dismissed_version_ = update_->version;
    on_changed_.Notify();
  }
}

bool UpdateChecker::dismissed() const {
  return update_ && dismissed_version_ &&
         *dismissed_version_ == update_->version;
}

base::CallbackListSubscription UpdateChecker::RegisterOnChanged(
    base::RepeatingClosure cb) {
  return on_changed_.Add(std::move(cb));
}

base::CallbackListSubscription UpdateChecker::ForAbout(
    AboutUpdateCallback callback) {
  callback.Run(AboutUpdateStatus::kChecking, std::u16string());
  CheckNow(base::BindOnce(
      [](base::WeakPtr<UpdateChecker> self, AboutUpdateCallback callback,
         bool found) {
        if (self) {
          self->ReportForAbout(callback);
        }
      },
      weak_factory_.GetWeakPtr(), callback));
  // Then as Sparkle downloads it.
  return RegisterOnChanged(base::BindRepeating(
      [](base::WeakPtr<UpdateChecker> self, AboutUpdateCallback callback) {
        if (self) {
          self->ReportForAbout(callback);
        }
      },
      weak_factory_.GetWeakPtr(), callback));
}

void UpdateChecker::ReportForAbout(const AboutUpdateCallback& callback) const {
  if (!update_) {
    if (feed_failed_) {
      callback.Run(AboutUpdateStatus::kFailed,
                   Tr(u"Impossible de joindre browith.me pour chercher une "
                      u"nouvelle version."));
    } else {
      callback.Run(AboutUpdateStatus::kUpToDate, std::u16string());
    }
    return;
  }
  const std::u16string label =
      base::UTF8ToUTF16(VersionLabel(update_->version));
  if (update_->ready) {
    callback.Run(
        AboutUpdateStatus::kMessage,
        Tr(u"Bro $1 est prêt : il s'installe au prochain lancement.", {label}));
  } else if (installs()) {
    callback.Run(AboutUpdateStatus::kUpdating, std::u16string());
  } else {
    callback.Run(AboutUpdateStatus::kMessage,
                 Tr(u"Bro $1 est disponible.", {label}));
  }
}

}  // namespace bro
