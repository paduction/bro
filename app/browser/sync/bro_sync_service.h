// iCloud sync with Bro for iPhone (docs/SYNC.md): the profile's Spaces,
// pinned entries and favorites, through BroSync (bro_sync_c.h). One per
// profile, started with its first window; off in incognito and before
// macOS 14.
//
// Bro's state is its prefs: what changes there goes up (a moment later),
// what comes down is written there, and the windows follow the prefs. Tabs
// keep their Space, pinned entry and favorite through the first sync's new
// ids, and become today tabs when theirs went on another device.

#ifndef BRO_BROWSER_SYNC_BRO_SYNC_SERVICE_H_
#define BRO_BROWSER_SYNC_BRO_SYNC_SERVICE_H_

#include <map>
#include <set>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ptr_exclusion.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_service_observer.h"
#include "components/history/core/browser/history_types.h"
#include "components/prefs/pref_change_registrar.h"

namespace bro::sync {

class BroSyncService : public ProfileObserver,
                       public content_settings::Observer,
                       public history::HistoryServiceObserver {
 public:
  // Another device and its open tabs ("Sur l'iPhone").
  struct RemoteTab {
    std::string url;
    std::u16string title;
    std::string space_id;
  };
  struct RemoteDevice {
    std::string id;
    std::u16string name;
    bool is_iphone = false;
    std::vector<RemoteTab> tabs;
  };

  // Starts `profile`'s sync once (the first window calls it).
  static void EnsureForProfile(Profile* profile);
  // Null when off the record, or before EnsureForProfile.
  static BroSyncService* ForProfile(Profile* profile);

  BroSyncService(const BroSyncService&) = delete;
  BroSyncService& operator=(const BroSyncService&) = delete;
  ~BroSyncService() override;

  // macOS 14 or later.
  static bool IsAvailable();
  bool IsEnabled() const;
  void SetEnabled(bool enabled);
  // What the settings show: bro_sync_status()'s JSON.
  std::string StatusJson() const;
  // Fetch what changed (a window came back to the front).
  void SyncSoon();
  // Deletes Bro's data from iCloud: once done, the sync turns off here (and
  // on the other devices).
  void DeleteCloudData();
  // The other devices syncing, the most recently updated first.
  std::vector<RemoteDevice> OtherDevices() const;
  // Sends a tab to device `device_id`: it opens there.
  void SendTab(const std::string& device_id,
               const std::string& url,
               const std::u16string& title);
  // The tabs may have changed (a window's controller says so): this Mac's
  // open tabs go up a moment later, when they did.
  void TabsChanged();
  // The status or the other devices changed.
  base::CallbackListSubscription RegisterOnChanged(
      base::RepeatingClosure callback);

 private:
  explicit BroSyncService(Profile* profile);

  void Start();
  void OnPrefsChanged();
  void FetchNow();
  void SendNow();
  void PublishTabs();
  std::string TabsJson() const;
  void OpenReceived(const std::string& tabs_json);
  // Bro's data was erased from iCloud: off, the settings say why.
  void TurnOffErased();
  std::string StateJson() const;
  // The sites where the ad blocker is off (the shield's switch: Chromium's
  // "Ads" setting), as the iPhone names them: the host without "www.".
  std::vector<std::string> AdblockOffSites() const;
  void ApplyAdblockOff(const base::ListValue& sites);
  void ApplySettings(const base::DictValue& settings);
  // The history: the last kHistoryDays days of this Mac's pages, read
  // again a moment after a visit; the other devices' pages added to it.
  void LoadHistory();
  void OnHistoryLoaded(history::QueryResults results);
  void ApplyVisits(const base::ListValue& visits);
  void AdoptJson(const std::string& state, const std::string& ids);

  static char* GetState(void* context);
  static void Adopt(void* context, const char* state, const char* ids);
  static void Changed(void* context);
  static void Received(void* context, const char* tabs_json);

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

  // history::HistoryServiceObserver:
  void OnURLVisited(history::HistoryService* history_service,
                    const history::VisitedURLInfo& info) override;
  void OnHistoryDeletions(history::HistoryService* history_service,
                          const history::DeletionInfo& deletion_info) override;
  void OnHistoryServiceLoaded(history::HistoryService* history_service) override;

  // content_settings::Observer:
  void OnContentSettingChanged(
      const ContentSettingsPattern& primary_pattern,
      const ContentSettingsPattern& secondary_pattern,
      ContentSettingsTypeSet content_type_set) override;

  raw_ptr<Profile> profile_;
  // The library's handle: an opaque Swift object, not memory of ours.
  RAW_PTR_EXCLUSION void* sync_ = nullptr;
  PrefChangeRegistrar registrar_;
  // Local changes go up a moment later (many come at once).
  base::OneShotTimer send_timer_;
  // And the other devices' changes come down regularly (iCloud's
  // notifications don't reach every Mac).
  base::RepeatingTimer fetch_timer_;
  base::OneShotTimer fetch_soon_timer_;
  base::OneShotTimer tabs_timer_;
  base::OneShotTimer history_timer_;
  // This Mac's recent pages, as last read: url → (title, last visit, count).
  struct Visit {
    std::u16string title;
    base::Time date;
    int count = 0;
  };
  std::map<std::string, Visit> visits_;
  // The pages as last synced: one gone from them was deleted elsewhere.
  std::set<std::string> synced_urls_;
  bool synced_once_ = false;
  base::CancelableTaskTracker history_tracker_;
  // Writing what came down: not a local change.
  bool adopting_ = false;
  // Turned off because Bro's data was erased from iCloud (the settings say
  // so until it's turned on again).
  bool erased_ = false;
  base::RepeatingClosureList on_changed_;
  base::ScopedObservation<Profile, ProfileObserver> observation_{this};
  base::ScopedObservation<HostContentSettingsMap, content_settings::Observer>
      content_settings_observation_{this};
  base::ScopedObservation<history::HistoryService,
                          history::HistoryServiceObserver>
      history_observation_{this};
  base::WeakPtrFactory<BroSyncService> weak_factory_{this};
};

}  // namespace bro::sync

#endif  // BRO_BROWSER_SYNC_BRO_SYNC_SERVICE_H_
