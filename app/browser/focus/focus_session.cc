#include "bro/browser/focus/focus_session.h"

#include <algorithm>
#include <string_view>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"
#include "url/gurl.h"

namespace bro::focus {

namespace {

// The break after a work period: a fifth of it, three times that after the
// fourth.
base::TimeDelta BreakAfter(int minutes, int completed) {
  const int length = std::max(5, minutes / 5);
  return Session::Minute() * (completed % 4 == 0 ? length * 3 : length);
}

bool MatchesSite(std::string_view host, std::string_view site) {
  return host == site ||
         (host.size() > site.size() && host.ends_with(site) &&
          host[host.size() - site.size() - 1] == '.');
}

// "https://www.youtube.com/" or "youtube.com" → "youtube.com".
std::string SiteOf(std::string text) {
  text = base::ToLowerASCII(base::TrimWhitespaceASCII(text, base::TRIM_ALL));
  if (const GURL url(text); url.is_valid() && url.has_host()) {
    text = url.host();
  } else if (const GURL with_scheme("https://" + text);
             with_scheme.is_valid() && with_scheme.has_host()) {
    text = with_scheme.host();
  }
  if (text.starts_with("www.")) {
    text = text.substr(4);
  }
  return text;
}

}  // namespace

void RegisterFocusPrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterIntegerPref(kMinutesPref, kDefaultMinutes);
  registry->RegisterBooleanPref(kBlockPref, true);
  base::ListValue sites;
  for (const std::string& site : DefaultSites()) {
    sites.Append(site);
  }
  registry->RegisterListPref(kSitesPref, std::move(sites));
}

std::vector<std::string> DefaultSites() {
  return {"youtube.com", "facebook.com", "instagram.com", "x.com",
          "twitter.com", "tiktok.com",   "reddit.com",    "twitch.tv",
          "netflix.com", "lemonde.fr",   "lefigaro.fr",   "bfmtv.com"};
}

std::vector<std::string> BlockedSites(PrefService* prefs) {
  std::vector<std::string> sites;
  for (const base::Value& site : prefs->GetList(kSitesPref)) {
    if (site.is_string() && !site.GetString().empty()) {
      sites.push_back(site.GetString());
    }
  }
  return sites;
}

void SetBlockedSites(PrefService* prefs, const std::vector<std::string>& sites) {
  base::ListValue list;
  for (const std::string& text : sites) {
    std::string site = SiteOf(text);
    if (!site.empty() && !list.contains(site)) {
      list.Append(std::move(site));
    }
  }
  prefs->SetList(kSitesPref, std::move(list));
}

// static
base::TimeDelta Session::Minute() {
  static const base::TimeDelta minute = [] {
    int seconds = 0;
    return base::StringToInt(
               base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                   "bro-focus-minute"),
               &seconds) &&
                   seconds > 0
               ? base::Seconds(seconds)
               : base::Minutes(1);
  }();
  return minute;
}

// static
Session& Session::Get() {
  static base::NoDestructor<Session> session;
  return *session;
}

Session::Session() = default;
Session::~Session() = default;

bool Session::IsTimed() const {
  return (phase_ == Phase::kFocus && minutes_ > 0) || phase_ == Phase::kBreak;
}

base::TimeDelta Session::Remaining() const {
  return IsTimed() ? std::max(base::TimeDelta(), end_ - base::Time::Now())
                   : base::TimeDelta();
}

void Session::Start(int minutes) {
  minutes_ = std::max(0, minutes);
  passes_.clear();
  SetPhase(Phase::kFocus, Minute() * minutes_);
}

void Session::Stop() {
  passes_.clear();
  SetPhase(Phase::kOff, base::TimeDelta());
}

void Session::SkipBreak() {
  if (phase_ == Phase::kBreak || phase_ == Phase::kBreakOver) {
    Start(minutes_);
  }
}

void Session::AddTime(base::TimeDelta time) {
  if (!IsTimed()) {
    return;
  }
  end_ += time;
  timer_.Start(FROM_HERE, Remaining(),
               base::BindOnce(&Session::OnTimer, base::Unretained(this)));
  observers_.Notify();
}

base::CallbackListSubscription Session::AddObserver(
    base::RepeatingClosure callback) {
  return observers_.Add(std::move(callback));
}

base::CallbackListSubscription Session::AddPeriodEndObserver(
    base::RepeatingClosure callback) {
  return period_end_observers_.Add(std::move(callback));
}

bool Session::ShouldBlock(PrefService* prefs, const GURL& url) const {
  if (!IsFocusing() || !prefs->GetBoolean(kBlockPref) ||
      !url.SchemeIsHTTPOrHTTPS()) {
    return false;
  }
  const std::string_view host = url.host();
  for (const auto& [site, until] : passes_) {
    if (MatchesSite(host, site) && until > base::Time::Now()) {
      return false;
    }
  }
  return std::ranges::any_of(BlockedSites(prefs), [&](const std::string& site) {
    return MatchesSite(host, site);
  });
}

void Session::AllowFor(const std::string& host) {
  passes_[host] = base::Time::Now() + kPass;
}

void Session::SetPhase(Phase phase, base::TimeDelta length) {
  phase_ = phase;
  timer_.Stop();
  if (IsTimed()) {
    end_ = base::Time::Now() + length;
    timer_.Start(FROM_HERE, length,
                 base::BindOnce(&Session::OnTimer, base::Unretained(this)));
  }
  observers_.Notify();
}

void Session::OnTimer() {
  if (phase_ == Phase::kFocus) {
    ++completed_;
    SetPhase(Phase::kBreak, BreakAfter(minutes_, completed_));
    period_end_observers_.Notify();
  } else if (phase_ == Phase::kBreak) {
    SetPhase(Phase::kBreakOver, base::TimeDelta());
    period_end_observers_.Notify();
  }
}

}  // namespace bro::focus
