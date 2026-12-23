#include "bro/browser/profiles/space_profiles.h"

#include <memory>
#include <set>
#include <string_view>
#include <utility>

#include "base/callback_list.h"
#include "base/containers/flat_map.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/spaces/tab_space_registry.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/lifetime/termination_notification.h"
#include "chrome/browser/profiles/delete_profile_helper.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_metrics.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/common/pref_names.h"
#include "components/content_settings/core/common/pref_names.h"
#include "components/language/core/browser/pref_names.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"

namespace bro::profiles {

namespace {

constexpr std::string_view kDirectoryPrefix = "Bro Profile ";

// A loaded Space profile, kept until Bro quits: its pages have no window of
// their own profile to keep it.
struct LoadedProfile {
  base::WeakPtr<Profile> window_profile;
  std::unique_ptr<ScopedProfileKeepAlive> keep_alive;
};

struct State {
  std::map<std::string, LoadedProfile> loaded;
  base::flat_map<BrowserWindowInterface*, IdProvider> new_tab;
  base::flat_map<BrowserWindowInterface*, Profile*> extensions;
  base::RepeatingCallbackList<void(Profile*)> on_loaded;
  base::CallbackListSubscription quitting;
};

State& GetState() {
  static base::NoDestructor<State> state;
  return *state;
}

bool IsPrivate(const content::BrowserContext* context) {
  // Only asks: BrowserContext's own is not const.
  return const_cast<content::BrowserContext*>(context)->IsOffTheRecord();
}

base::FilePath PathOf(const std::string& id) {
  return g_browser_process->profile_manager()->user_data_dir().AppendASCII(
      std::string(kDirectoryPrefix) + id);
}

// The settings of the common profile a new one starts with; then each has its
// own ("Réglages" from one of its Spaces).
constexpr const char* kFirstSettings[] = {
    prefs::kDownloadDefaultDirectory,
    prefs::kPromptForDownload,
    prefs::kCookieControlsMode,
    prefs::kEnableDoNotTrack,
    language::prefs::kAcceptLanguages,
    language::prefs::kSelectedLanguages,
    password_manager::prefs::kCredentialsEnableService,
};
// Bro's engine (DefaultSearchManager::kDefaultSearchProviderDataPrefName).
constexpr char kSearchEnginePref[] =
    "default_search_provider_data.template_url_data";

void CopySetting(PrefService* from, PrefService* to, const char* name) {
  const PrefService::Preference* setting = from->FindPreference(name);
  if (!setting || !to->FindPreference(name)) {
    return;
  }
  if (setting->IsDefaultValue()) {
    to->ClearPref(name);
  } else if (const base::Value* value = from->GetUserPrefValue(name)) {
    to->Set(name, *value);
  }
}

void Keep(Profile* window_profile, const std::string& id, Profile* profile) {
  State& state = GetState();
  if (state.loaded.contains(id)) {
    return;
  }
  if (!state.quitting) {
    state.quitting = browser_shutdown::AddAppTerminatingCallback(
        base::BindOnce([] { GetState().loaded.clear(); }));
  }
  state.loaded[id] = {
      window_profile->GetWeakPtr(),
      ScopedProfileKeepAlive::TryAcquire(
          profile, ProfileKeepAliveOrigin::kBrowserWindow)};
  PrefService* from = window_profile->GetPrefs();
  PrefService* to = profile->GetPrefs();
  if (!to->GetBoolean(spaces::kProfileMadePref)) {
    for (const char* name : kFirstSettings) {
      CopySetting(from, to, name);
    }
    to->SetBoolean(spaces::kProfileMadePref, true);
  }
  CopySetting(from, to, kSearchEnginePref);
  state.on_loaded.Notify(profile);
}

}  // namespace

bool IsSpaceProfile(const content::BrowserContext* context) {
  return context && !IsPrivate(context) && !IdOf(context).empty();
}

std::string IdOf(const content::BrowserContext* context) {
  if (!context) {
    return std::string();
  }
  const std::string name = context->GetPath().BaseName().MaybeAsASCII();
  return name.starts_with(kDirectoryPrefix)
             ? name.substr(kDirectoryPrefix.size())
             : std::string();
}

Profile* WindowProfileOf(Profile* profile) {
  if (!IsSpaceProfile(profile)) {
    return profile;
  }
  const auto& loaded = GetState().loaded;
  auto it = loaded.find(IdOf(profile));
  Profile* window_profile =
      it != loaded.end() ? it->second.window_profile.get() : nullptr;
  return window_profile ? window_profile : profile;
}

Profile* BroProfileOf(content::WebContents* contents) {
  return WindowProfileOf(
      Profile::FromBrowserContext(contents->GetBrowserContext()));
}

std::vector<Profile*> Loaded(Profile* window_profile) {
  std::vector<Profile*> all = {window_profile};
  if (!window_profile->IsOffTheRecord()) {
    for (const auto& [id, loaded] : GetState().loaded) {
      if (loaded.window_profile.get() == window_profile) {
        if (Profile* profile = Find(window_profile, id)) {
          all.push_back(profile);
        }
      }
    }
  }
  return all;
}

base::CallbackListSubscription AddLoadedCallback(
    base::RepeatingCallback<void(Profile*)> loaded) {
  return GetState().on_loaded.Add(std::move(loaded));
}

void ShareSearchEngine(Profile* window_profile) {
  for (Profile* profile : Loaded(window_profile)) {
    if (profile != window_profile) {
      CopySetting(window_profile->GetPrefs(), profile->GetPrefs(),
                  kSearchEnginePref);
    }
  }
}

bool CanShareWindow(const content::BrowserContext* window,
                    const content::BrowserContext* tab) {
  return window == tab ||
         (window && tab && !IsPrivate(window) && !IsPrivate(tab) &&
          (IsSpaceProfile(window) || IsSpaceProfile(tab)));
}

Profile* Find(Profile* window_profile, const std::string& id) {
  if (id.empty() || window_profile->IsOffTheRecord()) {
    return window_profile;
  }
  return GetState().loaded.contains(id)
             ? g_browser_process->profile_manager()->GetProfileByPath(
                   PathOf(id))
             : nullptr;
}

Profile* Get(Profile* window_profile, const std::string& id) {
  if (Profile* profile = Find(window_profile, id)) {
    return profile;
  }
  LOG(ERROR) << "Bro: profile " << id << " is not loaded";
  return window_profile;
}

void LoadInUse(Profile* window_profile) {
  if (!window_profile || window_profile->IsOffTheRecord() ||
      IsSpaceProfile(window_profile)) {
    return;
  }
  std::set<std::string> ids;
  for (const spaces::Space& space :
       spaces::LoadSpaces(window_profile->GetPrefs())) {
    if (!space.profile.empty()) {
      ids.insert(space.profile);
    }
  }
  for (const std::string& id : ids) {
    if (Profile* profile =
            g_browser_process->profile_manager()->GetProfile(PathOf(id))) {
      Keep(window_profile, id, profile);
    }
  }
}

void Load(Profile* window_profile,
          const std::string& id,
          base::OnceCallback<void(Profile*)> done) {
  if (Profile* profile = Find(window_profile, id)) {
    std::move(done).Run(profile);
    return;
  }
  g_browser_process->profile_manager()->CreateProfileAsync(
      PathOf(id),
      base::BindOnce(
          [](base::WeakPtr<Profile> window_profile, std::string id,
             base::OnceCallback<void(Profile*)> done, Profile* profile) {
            if (profile && window_profile) {
              Keep(window_profile.get(), id, profile);
            }
            std::move(done).Run(profile);
          },
          window_profile->GetWeakPtr(), id, std::move(done)));
}

void Delete(Profile* window_profile, const std::string& id) {
  if (id.empty() || window_profile->IsOffTheRecord()) {
    return;
  }
  // Kept loaded until Bro quits, if it is (GetState().loaded): what is left
  // of its pages may still ask for it.
  g_browser_process->profile_manager()
      ->GetDeleteProfileHelper()
      .MaybeScheduleProfileForDeletion(
          PathOf(id), base::DoNothing(),
          ProfileMetrics::DELETE_PROFILE_SETTINGS);
}

void SetNewTabProfile(BrowserWindowInterface* window, IdProvider provider) {
  if (provider) {
    GetState().new_tab[window] = std::move(provider);
  } else {
    // The window goes.
    GetState().new_tab.erase(window);
    GetState().extensions.erase(window);
  }
}

Profile* ForNewTab(BrowserWindowInterface* window, Profile* window_profile) {
  auto it = GetState().new_tab.find(window);
  return it == GetState().new_tab.end()
             ? window_profile
             : Get(window_profile, it->second.Run());
}

Profile* ExtensionsProfile(BrowserWindowInterface* window) {
  auto it = GetState().extensions.find(window);
  return it == GetState().extensions.end() ? window->GetProfile() : it->second;
}

void SetExtensionsProfile(BrowserWindowInterface* window, Profile* profile) {
  if (profile && profile != window->GetProfile()) {
    GetState().extensions[window] = profile;
  } else {
    GetState().extensions.erase(window);
  }
}

Profile* ForRestoredTab(Profile* window_profile,
                        const std::map<std::string, std::string>& tab_data) {
  PrefService* prefs = window_profile->GetPrefs();
  auto favorite = tab_data.find(spaces::kFavoriteKey);
  auto space = tab_data.find(spaces::kSpaceKey);
  return Get(window_profile,
             spaces::ProfileOfTab(
                 prefs, space != tab_data.end() ? space->second : std::string(),
                 favorite != tab_data.end() ? favorite->second
                                            : std::string()));
}

}  // namespace bro::profiles
