#include "bro/browser/sync/bro_sync_service.h"

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <set>

#include "base/files/file_path.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "bro/browser/focus/focus_session.h"
#include "bro/browser/spaces/favorites.h"
#include "bro/browser/spaces/link_rules.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/spaces/tab_space_registry.h"
#include "bro/browser/sync/bro_sync_c.h"
#include "bro/browser/ui/spaces_controller.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_pattern.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

namespace bro::sync {
namespace {

std::map<Profile*, std::unique_ptr<BroSyncService>>& Services() {
  static base::NoDestructor<std::map<Profile*, std::unique_ptr<BroSyncService>>>
      services;
  return *services;
}

constexpr base::TimeDelta kSendDelay = base::Seconds(2);
constexpr base::TimeDelta kFetchEvery = base::Minutes(2);
constexpr base::TimeDelta kTabsDelay = base::Seconds(3);
constexpr size_t kMaxTabs = 50;
// The history that syncs: the last 90 days (as BroSync's), 3000 pages at most.
constexpr base::TimeDelta kHistoryDays = base::Days(90);
constexpr int kMaxVisits = 3000;
// A visit: the history is read again a moment later (pages come in bursts).
constexpr base::TimeDelta kHistoryDelay = base::Seconds(30);

// Bro Mac's shared settings: their key in iCloud, their pref. Shared with
// another Mac (the iPhone has none of these yet, and keeps them as they
// come).
constexpr std::pair<const char*, const char*> kSharedPrefs[] = {
    {"reader", spaces::kReaderPref},
    {"link_rules", spaces::kLinkRulesPref},
    {"little_bro", spaces::kLittleBroPref},
    {"focus.minutes", focus::kMinutesPref},
    {"focus.block", focus::kBlockPref},
    {"focus.sites", focus::kSitesPref},
};

// "https://www.lemonde.fr:443" or "[*.]lemonde.fr": "lemonde.fr".
std::string SiteOf(const ContentSettingsPattern& pattern) {
  std::string host(pattern.ToRepresentativeUrl().host());
  if (host.starts_with("www.")) {
    host = host.substr(4);
  }
  return host;
}

}  // namespace

// static
void BroSyncService::EnsureForProfile(Profile* profile) {
  if (!profile || profile->IsOffTheRecord() || Services().contains(profile)) {
    return;
  }
  Services()[profile] = base::WrapUnique(new BroSyncService(profile));
}

// static
BroSyncService* BroSyncService::ForProfile(Profile* profile) {
  auto it = Services().find(profile);
  return it == Services().end() ? nullptr : it->second.get();
}

// static
bool BroSyncService::IsAvailable() {
  return bro_sync_available();
}

BroSyncService::BroSyncService(Profile* profile) : profile_(profile) {
  observation_.Observe(profile);
  registrar_.Init(profile->GetPrefs());
  for (const char* pref : {spaces::kSpacesPref, spaces::kFavoritesPref}) {
    registrar_.Add(pref, base::BindRepeating(&BroSyncService::OnPrefsChanged,
                                             base::Unretained(this)));
  }
  for (const auto& [key, pref] : kSharedPrefs) {
    registrar_.Add(pref, base::BindRepeating(&BroSyncService::OnPrefsChanged,
                                             base::Unretained(this)));
  }
  content_settings_observation_.Observe(
      HostContentSettingsMapFactory::GetForProfile(profile));
  if (history::HistoryService* history = HistoryServiceFactory::GetForProfile(
          profile, ServiceAccessType::EXPLICIT_ACCESS)) {
    history_observation_.Observe(history);
    if (history->BackendLoaded()) {
      LoadHistory();
    }
  }
  if (IsEnabled()) {
    Start();
  }
}

BroSyncService::~BroSyncService() {
  if (sync_) {
    bro_sync_destroy(sync_);
  }
}

bool BroSyncService::IsEnabled() const {
  return IsAvailable() &&
         profile_->GetPrefs()->GetBoolean(spaces::kSyncEnabledPref);
}

void BroSyncService::SetEnabled(bool enabled) {
  profile_->GetPrefs()->SetBoolean(spaces::kSyncEnabledPref, enabled);
  erased_ = false;
  if (enabled) {
    Start();
  } else if (sync_) {
    fetch_timer_.Stop();
    send_timer_.Stop();
    fetch_soon_timer_.Stop();
    bro_sync_stop(sync_);
    bro_sync_destroy(sync_);
    sync_ = nullptr;
  }
  on_changed_.Notify();
}

void BroSyncService::Start() {
  if (sync_ || !IsAvailable()) {
    return;
  }
  const std::string store =
      profile_->GetPath().Append("Bro Sync.json").value();
  sync_ = bro_sync_create(store.c_str(), this, &BroSyncService::GetState,
                          &BroSyncService::Adopt, &BroSyncService::Changed,
                          &BroSyncService::Received);
  VLOG(1) << "Bro sync: " << (sync_ ? "started" : "unavailable") << ", "
          << store;
  if (!sync_) {
    return;
  }
  bro_sync_start(sync_);
  LoadHistory();
  fetch_timer_.Start(FROM_HERE, kFetchEvery,
                     base::BindRepeating(&BroSyncService::SyncSoon,
                                         base::Unretained(this)));
}

std::string BroSyncService::StatusJson() const {
  if (!IsAvailable()) {
    return R"({"state":"unavailable"})";
  }
  if (!sync_) {
    return erased_ ? R"({"state":"erased"})" : R"({"state":"off"})";
  }
  char* status = bro_sync_status(sync_);
  std::string result = status ? status : "{}";
  bro_sync_free(status);
  return result;
}

void BroSyncService::SyncSoon() {
  if (!sync_) {
    return;
  }
  // Several windows coming back at once: one fetch.
  fetch_soon_timer_.Start(FROM_HERE, base::Milliseconds(300),
                          base::BindOnce(&BroSyncService::FetchNow,
                                         base::Unretained(this)));
}

// Through the service, not the library's pointer: the sync may have been
// turned off meanwhile.
void BroSyncService::FetchNow() {
  if (sync_) {
    bro_sync_now(sync_);
  }
}

void BroSyncService::SendNow() {
  if (sync_) {
    bro_sync_local_changed(sync_, nullptr);
  }
}

void BroSyncService::DeleteCloudData() {
  if (!sync_) {
    return;
  }
  // Done, the status says "erased" (Changed() turns the sync off).
  bro_sync_delete_cloud_data(sync_);
}

void BroSyncService::TurnOffErased() {
  if (!sync_) {
    return;
  }
  SetEnabled(false);
  erased_ = true;
  on_changed_.Notify();
}

std::vector<BroSyncService::RemoteDevice> BroSyncService::OtherDevices()
    const {
  std::vector<RemoteDevice> result;
  std::optional<base::DictValue> status =
      base::JSONReader::ReadDict(StatusJson(), base::JSON_PARSE_RFC);
  const base::ListValue* devices = status ? status->FindList("devices") : nullptr;
  if (!devices) {
    return result;
  }
  for (const base::Value& value : *devices) {
    const base::DictValue& dict = value.GetDict();
    RemoteDevice device;
    if (const std::string* id = dict.FindString("device")) {
      device.id = *id;
    }
    if (const std::string* name = dict.FindString("name")) {
      device.name = base::UTF8ToUTF16(*name);
    }
    const std::string* kind = dict.FindString("kind");
    device.is_iphone = kind && *kind == "iphone";
    if (const base::ListValue* tabs = dict.FindList("tabs")) {
      for (const base::Value& tab : *tabs) {
        const std::string* url = tab.GetDict().FindString("url");
        const std::string* title = tab.GetDict().FindString("title");
        const std::string* space = tab.GetDict().FindString("space");
        if (url) {
          device.tabs.push_back(
              {*url, base::UTF8ToUTF16(title ? *title : std::string()),
               space ? *space : std::string()});
        }
      }
    }
    if (!device.id.empty()) {
      result.push_back(std::move(device));
    }
  }
  return result;
}

void BroSyncService::SendTab(const std::string& device_id,
                             const std::string& url,
                             const std::u16string& title) {
  if (sync_) {
    bro_sync_send_tab(sync_, device_id.c_str(), url.c_str(),
                      base::UTF16ToUTF8(title).c_str());
  }
}

void BroSyncService::TabsChanged() {
  if (!sync_) {
    return;
  }
  tabs_timer_.Start(FROM_HERE, kTabsDelay,
                    base::BindOnce(&BroSyncService::PublishTabs,
                                   base::Unretained(this)));
}

void BroSyncService::PublishTabs() {
  if (!sync_) {
    return;
  }
  // The library sends them only when they changed (and once it has joined:
  // no memory of them here, they'd never go if given too early).
  bro_sync_local_changed(sync_, TabsJson().c_str());
}

// This Mac's open tabs for the other devices ("Sur le Mac"): today's tabs
// of every window (pinned sites and favorites sync as such), web pages
// only, [{url, title, space}].
std::string BroSyncService::TabsJson() const {
  base::ListValue list;
  for (SpacesController* window : SpacesController::ForProfile(profile_)) {
    for (const auto& [tab, space] : window->AllTabs()) {
      if (list.size() == kMaxTabs) {
        break;
      }
      if (spaces::GetTabValue(tab->GetHandle(), spaces::kPinnedKey)) {
        continue;
      }
      const GURL& url = tab->GetContents()->GetLastCommittedURL();
      if (!url.SchemeIsHTTPOrHTTPS()) {
        continue;
      }
      base::DictValue entry;
      entry.Set("url", url.spec());
      entry.Set("title", tab->GetContents()->GetTitle());
      entry.Set("space", space ? space->id : std::string());
      list.Append(std::move(entry));
    }
  }
  return base::WriteJson(list).value_or("[]");
}

// Tabs the iPhone sent ("Continuer sur le Mac"): each opens, shown, in the
// first window's active Space.
void BroSyncService::OpenReceived(const std::string& tabs_json) {
  std::optional<base::ListValue> tabs =
      base::JSONReader::ReadList(tabs_json, base::JSON_PARSE_RFC);
  std::vector<SpacesController*> windows =
      SpacesController::ForProfile(profile_);
  if (!tabs || windows.empty()) {
    return;
  }
  for (const base::Value& tab : *tabs) {
    if (const std::string* url = tab.GetDict().FindString("url")) {
      GURL gurl(*url);
      if (gurl.SchemeIsHTTPOrHTTPS()) {
        windows.front()->OpenInNewTab(gurl);
      }
    }
  }
}

base::CallbackListSubscription BroSyncService::RegisterOnChanged(
    base::RepeatingClosure callback) {
  return on_changed_.Add(std::move(callback));
}

void BroSyncService::OnPrefsChanged() {
  if (!sync_ || adopting_) {
    return;
  }
  send_timer_.Start(FROM_HERE, kSendDelay,
                    base::BindOnce(&BroSyncService::SendNow,
                                   base::Unretained(this)));
}

// What Bro shares, in the prefs' own format. The history isn't the Mac's
// yet (docs/SYNC.md S6): an empty list deletes nothing.
std::string BroSyncService::StateJson() const {
  PrefService* prefs = profile_->GetPrefs();
  base::DictValue state;
  state.Set("spaces", prefs->GetList(spaces::kSpacesPref).Clone());
  state.Set("favorites", prefs->GetList(spaces::kFavoritesPref).Clone());
  // The other devices' settings as they came, Bro Mac's own as they are.
  // A setting never changed here and not in iCloud yet stays out: a new Mac
  // would otherwise impose its defaults on the others (the first sync takes
  // iCloud's values).
  base::DictValue settings = prefs->GetDict(spaces::kSyncSettingsPref).Clone();
  for (const auto& [key, pref] : kSharedPrefs) {
    if (prefs->FindPreference(pref)->IsDefaultValue() && !settings.contains(key)) {
      continue;
    }
    settings.Set(key, base::WriteJson(prefs->GetValue(pref)).value_or(""));
  }
  state.Set("settings", std::move(settings));
  base::ListValue sites;
  for (const std::string& site : AdblockOffSites()) {
    sites.Append(site);
  }
  state.Set("adblock_off", std::move(sites));
  // Pages not read yet: none, which deletes nothing (only a deletion here
  // deletes pages there).
  base::ListValue visits;
  for (const auto& [url, visit] : visits_) {
    base::DictValue entry;
    entry.Set("url", url);
    entry.Set("title", visit.title);
    entry.Set("date", visit.date.InSecondsFSinceUnixEpoch());
    entry.Set("count", visit.count);
    visits.Append(std::move(entry));
  }
  state.Set("visits", std::move(visits));
  return base::WriteJson(state).value_or("{}");
}

void BroSyncService::LoadHistory() {
  history::HistoryService* history = HistoryServiceFactory::GetForProfile(
      profile_, ServiceAccessType::EXPLICIT_ACCESS);
  if (!history || !sync_) {
    return;
  }
  history::QueryOptions options;
  options.begin_time = base::Time::Now() - kHistoryDays;
  options.max_count = kMaxVisits;
  options.duplicate_policy = history::QueryOptions::REMOVE_ALL_DUPLICATES;
  history->QueryHistory(std::u16string(), options,
                        base::BindOnce(&BroSyncService::OnHistoryLoaded,
                                       weak_factory_.GetWeakPtr()),
                        &history_tracker_);
}

void BroSyncService::OnHistoryLoaded(history::QueryResults results) {
  visits_.clear();
  for (const history::URLResult& row : results) {
    if (row.url().SchemeIsHTTPOrHTTPS()) {
      visits_[row.url().spec()] = {row.title(), row.visit_time(),
                                   std::max(row.visit_count(), 1)};
    }
  }
  OnPrefsChanged();
}

// The pages as synced: those new here (the iPhone's, or visited again
// there) join the history, marked as synced; those gone were deleted on
// another device.
void BroSyncService::ApplyVisits(const base::ListValue& list) {
  history::HistoryService* history = HistoryServiceFactory::GetForProfile(
      profile_, ServiceAccessType::EXPLICIT_ACCESS);
  if (!history) {
    return;
  }
  std::set<std::string> urls;
  for (const base::Value& value : list) {
    const base::DictValue& dict = value.GetDict();
    const std::string* url = dict.FindString("url");
    std::optional<double> date = dict.FindDouble("date");
    if (!url || !date) {
      continue;
    }
    urls.insert(*url);
    const base::Time time = base::Time::FromSecondsSinceUnixEpoch(*date);
    auto it = visits_.find(*url);
    if (it != visits_.end() && it->second.date >= time - base::Seconds(1)) {
      continue;
    }
    GURL gurl(*url);
    if (!gurl.SchemeIsHTTPOrHTTPS()) {
      continue;
    }
    const std::string* title = dict.FindString("title");
    const int count = dict.FindInt("count").value_or(1);
    std::u16string title16 = base::UTF8ToUTF16(title ? *title : std::string());
    history->AddPageWithDetails(gurl, title16, count, 0, time, false,
                                history::SOURCE_SYNCED);
    visits_[*url] = {title16, time, count};
  }
  if (synced_once_) {
    std::vector<GURL> gone;
    for (const std::string& url : synced_urls_) {
      if (!urls.contains(url)) {
        gone.emplace_back(url);
        visits_.erase(url);
      }
    }
    if (!gone.empty()) {
      history->DeleteURLs(gone);
    }
  }
  synced_urls_ = std::move(urls);
  synced_once_ = true;
}

void BroSyncService::OnURLVisited(history::HistoryService* history_service,
                                  const history::VisitedURLInfo& info) {
  history_timer_.Start(FROM_HERE, kHistoryDelay,
                       base::BindOnce(&BroSyncService::LoadHistory,
                                      base::Unretained(this)));
}

// Deleted here: deleted everywhere (pages too old to sync leave on their own:
// not deletions).
void BroSyncService::OnHistoryDeletions(
    history::HistoryService* history_service,
    const history::DeletionInfo& deletion_info) {
  if (!sync_ || deletion_info.is_from_expiration()) {
    return;
  }
  if (deletion_info.IsAllHistory()) {
    visits_.clear();
    synced_urls_.clear();
    bro_sync_clear_history(sync_);
    return;
  }
  base::ListValue urls;
  for (const history::URLRow& row : deletion_info.deleted_rows()) {
    const std::string url = row.url().spec();
    visits_.erase(url);
    synced_urls_.erase(url);
    urls.Append(url);
  }
  if (!urls.empty()) {
    bro_sync_delete_visits(sync_, base::WriteJson(urls).value_or("[]").c_str());
  }
}

void BroSyncService::OnHistoryServiceLoaded(
    history::HistoryService* history_service) {
  LoadHistory();
}

std::vector<std::string> BroSyncService::AdblockOffSites() const {
  std::set<std::string> sites;
  for (const ContentSettingPatternSource& rule :
       HostContentSettingsMapFactory::GetForProfile(profile_)
           ->GetSettingsForOneType(ContentSettingsType::ADS)) {
    if (rule.source == content_settings::ProviderType::kPrefProvider &&
        rule.GetContentSetting() == CONTENT_SETTING_ALLOW) {
      std::string site = SiteOf(rule.primary_pattern);
      if (!site.empty()) {
        sites.insert(std::move(site));
      }
    }
  }
  return std::vector<std::string>(sites.begin(), sites.end());
}

// The sites as synced: a site new here allowed with its subdomains (www.
// too, as the iPhone's), a site gone here ad-blocked again.
void BroSyncService::ApplyAdblockOff(const base::ListValue& list) {
  std::set<std::string> wanted;
  for (const base::Value& site : list) {
    if (site.is_string() && !site.GetString().empty()) {
      wanted.insert(site.GetString());
    }
  }
  HostContentSettingsMap* map =
      HostContentSettingsMapFactory::GetForProfile(profile_);
  std::set<std::string> present;
  for (const ContentSettingPatternSource& rule :
       map->GetSettingsForOneType(ContentSettingsType::ADS)) {
    if (rule.source != content_settings::ProviderType::kPrefProvider ||
        rule.GetContentSetting() != CONTENT_SETTING_ALLOW) {
      continue;
    }
    std::string site = SiteOf(rule.primary_pattern);
    if (wanted.contains(site)) {
      present.insert(site);
    } else {
      map->SetContentSettingCustomScope(rule.primary_pattern,
                                        rule.secondary_pattern,
                                        ContentSettingsType::ADS,
                                        CONTENT_SETTING_DEFAULT);
    }
  }
  for (const std::string& site : wanted) {
    if (!present.contains(site)) {
      map->SetContentSettingCustomScope(
          ContentSettingsPattern::FromString("[*.]" + site),
          ContentSettingsPattern::Wildcard(), ContentSettingsType::ADS,
          CONTENT_SETTING_ALLOW);
    }
  }
}

void BroSyncService::ApplySettings(const base::DictValue& settings) {
  PrefService* prefs = profile_->GetPrefs();
  prefs->SetDict(spaces::kSyncSettingsPref, settings.Clone());
  for (const auto& [key, pref] : kSharedPrefs) {
    const std::string* json = settings.FindString(key);
    if (!json) {
      continue;
    }
    std::optional<base::Value> value =
        base::JSONReader::Read(*json, base::JSON_PARSE_RFC);
    const base::Value& current = prefs->GetValue(pref);
    if (value && value->type() == current.type() && *value != current) {
      prefs->Set(pref, std::move(*value));
    }
  }
}

void BroSyncService::OnContentSettingChanged(
    const ContentSettingsPattern& primary_pattern,
    const ContentSettingsPattern& secondary_pattern,
    ContentSettingsTypeSet content_type_set) {
  if (content_type_set.Contains(ContentSettingsType::ADS)) {
    OnPrefsChanged();
  }
}

void BroSyncService::AdoptJson(const std::string& state_json,
                               const std::string& ids_json) {
  std::optional<base::DictValue> state =
      base::JSONReader::ReadDict(state_json, base::JSON_PARSE_RFC);
  if (!state) {
    return;
  }
  const base::ListValue* spaces = state->FindList("spaces");
  const base::ListValue* favorites = state->FindList("favorites");
  // Never no Space (Bro would make new ones, with new ids).
  if (!spaces || spaces->empty() || !favorites) {
    return;
  }
  std::map<std::string, std::string> ids;
  if (std::optional<base::DictValue> dict =
          base::JSONReader::ReadDict(ids_json, base::JSON_PARSE_RFC)) {
    for (auto [from, to] : *dict) {
      if (to.is_string()) {
        ids[from] = to.GetString();
      }
    }
  }
  std::vector<SpacesController*> windows =
      SpacesController::ForProfile(profile_);
  adopting_ = true;
  // Tabs follow the first sync's ids before the Spaces they point to change.
  if (!ids.empty()) {
    for (SpacesController* window : windows) {
      window->RenameSyncedIds(ids);
    }
  }
  PrefService* prefs = profile_->GetPrefs();
  prefs->SetList(spaces::kSpacesPref, spaces->Clone());
  prefs->SetList(spaces::kFavoritesPref, favorites->Clone());
  if (const base::DictValue* settings = state->FindDict("settings")) {
    ApplySettings(*settings);
  }
  if (const base::ListValue* sites = state->FindList("adblock_off")) {
    ApplyAdblockOff(*sites);
  }
  if (const base::ListValue* visits = state->FindList("visits")) {
    ApplyVisits(*visits);
  }
  for (SpacesController* window : windows) {
    window->DropStaleTabIds();
  }
  adopting_ = false;
}

// static
char* BroSyncService::GetState(void* context) {
  return strdup(static_cast<BroSyncService*>(context)->StateJson().c_str());
}

// static
void BroSyncService::Adopt(void* context, const char* state, const char* ids) {
  static_cast<BroSyncService*>(context)->AdoptJson(state ? state : "",
                                                   ids ? ids : "");
}

// static
void BroSyncService::Changed(void* context) {
  auto* self = static_cast<BroSyncService*>(context);
  // Bro's data erased from iCloud (here or on another device): the sync
  // turns off, after this call (it destroys the library).
  std::optional<base::DictValue> status =
      base::JSONReader::ReadDict(self->StatusJson(), base::JSON_PARSE_RFC);
  const std::string* state = status ? status->FindString("state") : nullptr;
  if (state && *state == "erased") {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&BroSyncService::TurnOffErased,
                                  self->weak_factory_.GetWeakPtr()));
  }
  self->on_changed_.Notify();
  // The other devices' tabs show in the sidebars.
  for (SpacesController* window : SpacesController::ForProfile(self->profile_)) {
    window->OnSyncDevicesChanged();
  }
}

// static
void BroSyncService::Received(void* context, const char* tabs_json) {
  static_cast<BroSyncService*>(context)->OpenReceived(tabs_json ? tabs_json
                                                                : "[]");
}

void BroSyncService::OnProfileWillBeDestroyed(Profile* profile) {
  content_settings_observation_.Reset();
  history_observation_.Reset();
  history_tracker_.TryCancelAll();
  if (sync_) {
    bro_sync_store_now(sync_);
  }
  // Deletes this.
  Services().erase(profile);
}

}  // namespace bro::sync
