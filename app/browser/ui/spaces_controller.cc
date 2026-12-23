#include "bro/browser/ui/spaces_controller.h"

#include <algorithm>
#include <iterator>
#include <set>

#include "base/auto_reset.h"
#include "base/barrier_closure.h"
#include "base/command_line.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/uuid.h"
#include "bro/browser/focus/focus_session.h"
#include "bro/browser/import/import_source.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "bro/browser/spaces/arc_import.h"
#include "bro/browser/spaces/link_rules.h"
#include "bro/browser/spaces/notification_count.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/spaces/space_partitions.h"
#include "bro/browser/sync/bro_sync_service.h"
#include "bro/browser/sync/icloud_passwords.h"
#include "bro/browser/ui/about_update_hook.h"
#include "bro/browser/ui/about_window.h"
#include "bro/browser/ui/app_icon.h"
#include "bro/browser/ui/appearance.h"
#include "bro/browser/ui/apple_ai.h"
#include "bro/browser/ui/auto_pip.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/cookie_consent.h"
#include "bro/browser/ui/default_browser_card.h"
#include "bro/browser/ui/default_browser_hook.h"
#include "bro/browser/ui/forget_site.h"
#include "bro/browser/ui/import_service.h"
#include "bro/browser/ui/invites.h"
#include "bro/browser/ui/little_bro.h"
#include "bro/browser/ui/mcp_page.h"
#include "bro/browser/ui/native_messaging_hosts.h"
#include "bro/browser/ui/page_watcher.h"
#include "bro/browser/ui/pip_hook.h"
#include "bro/browser/ui/resource_sampler.h"
#include "bro/browser/ui/site_boost.h"
#include "bro/browser/ui/spaces_menu.h"
#include "bro/browser/ui/split_grid.h"
#include "bro/browser/ui/update_checker.h"
#include "bro/browser/ui/webkit_offer.h"
#include "bro/browser/webkit/webkit_page.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/history/history_tab_helper.h"
#include "chrome/browser/performance_manager/policies/discard_eligibility_policy.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_source.h"
#include "chrome/browser/resource_coordinator/utils.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/tab_list/tab_removed_reason.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/exclusive_access/exclusive_access_manager.h"
#include "chrome/browser/ui/exclusive_access/fullscreen_controller.h"
#include "chrome/browser/ui/performance_controls/tab_resource_usage_tab_helper.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/alert/tab_alert_controller.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_muted_utils.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/performance_manager/public/freezing/freezing.h"
#include "components/performance_manager/public/performance_manager.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_alert.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/restore_type.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "ui/base/base_window.h"
#include "ui/base/page_transition_types.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/range/range.h"
#include "ui/gfx/text_elider.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace bro {

using spaces::kFavoriteKey;
using spaces::kHomeKey;
using spaces::kPinnedKey;
using spaces::kSpaceKey;

namespace {

// A Space's name compared as the sync's first join does: case and French
// accents aside ("perso" is "Perso").
std::string FoldedName(const std::string& name) {
  std::u16string folded = base::i18n::ToLower(base::UTF8ToUTF16(name));
  for (char16_t& c : folded) {
    switch (c) {
      case u'à': case u'â': case u'ä': c = u'a'; break;
      case u'é': case u'è': case u'ê': case u'ë': c = u'e'; break;
      case u'î': case u'ï': c = u'i'; break;
      case u'ô': case u'ö': c = u'o'; break;
      case u'ù': case u'û': case u'ü': c = u'u'; break;
      case u'ç': c = u'c'; break;
      default: break;
    }
  }
  return base::UTF16ToUTF8(
      base::TrimWhitespace(folded, base::TRIM_ALL));
}

// --bro-idle-seconds=FREEZE,SLEEP (tests): instead of kFreezeAfter and
// kSleepAfter.
struct IdleTimes {
  std::optional<base::TimeDelta> freeze;
  std::optional<base::TimeDelta> sleep;
};
const IdleTimes& TestIdleTimes() {
  static const IdleTimes times = [] {
    IdleTimes result;
    const std::vector<std::string> parts = base::SplitString(
        base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
            "bro-idle-seconds"),
        ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
    int freeze = 0, sleep = 0;
    if (parts.size() == 2 && base::StringToInt(parts[0], &freeze) &&
        base::StringToInt(parts[1], &sleep)) {
      result.freeze = base::Seconds(freeze);
      result.sleep = base::Seconds(sleep);
    }
    return result;
  }();
  return times;
}

base::flat_map<BrowserWindowInterface*, SpacesController*>& Controllers() {
  static base::NoDestructor<
      base::flat_map<BrowserWindowInterface*, SpacesController*>>
      controllers;
  return *controllers;
}

// The pinned site of `tree` (folders included) on `page`, or "".
std::string SiteEntryFor(const spaces::PinnedTree& tree, const GURL& page) {
  for (const spaces::PinnedEntry& entry : tree) {
    if (!entry.is_folder() && GURL(entry.url).GetWithoutRef() == page) {
      return entry.id;
    }
    if (std::string id = SiteEntryFor(entry.children, page); !id.empty()) {
      return id;
    }
  }
  return std::string();
}

}  // namespace

// static
SpacesController* SpacesController::FromWindow(
    BrowserWindowInterface* window) {
  auto it = Controllers().find(window);
  return it == Controllers().end() ? nullptr : it->second;
}

std::vector<SpacesController*> SpacesController::ForProfile(Profile* profile) {
  std::vector<SpacesController*> result;
  for (const auto& [window, controller] : Controllers()) {
    if (controller->profile() == profile) {
      result.push_back(controller);
    }
  }
  return result;
}

// Watches the shown page of a window left while still in sight (on another
// screen): once covered or minimized, the window is really left.
class SpacesController::SightWatch : public content::WebContentsObserver {
 public:
  SightWatch(SpacesController* controller, content::WebContents* contents)
      : content::WebContentsObserver(contents), controller_(controller) {}

  void OnVisibilityChanged(content::Visibility visibility) override {
    if (visibility == content::Visibility::VISIBLE) {
      return;
    }
    // Not from within this notification: the check deletes this watch.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&SpacesController::WindowOutOfSight,
                       controller_->weak_factory_.GetWeakPtr()));
  }

 private:
  const raw_ptr<SpacesController> controller_;
};

SpacesController::SpacesController(BrowserWindowInterface* browser)
    : browser_(browser), model_(browser->GetTabStripModel()) {
  Controllers()[browser] = this;
  AllowAutoPictureInPicture(profile());
  if (!HasPipNewWindowHandler()) {
    SetPipNewWindowHandler(base::BindRepeating(&OpenVideoInNewWindow));
  }
  // The icon chosen for Bro, its light or dark.
  ApplyAppIcon(profile()->GetPrefs());
  ApplyAppearance(profile()->GetPrefs());
  // The menu bar's Spaces menu (Chromium's Bookmarks).
  InstallSpacesMenu();
  // A Space's own engine of before becomes Bro's, once the engines are
  // loaded.
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&SpacesController::AdoptSpaceSearch,
                     weak_factory_.GetWeakPtr()),
      base::Seconds(5));
  // Development aid: --bro-spaces-menu-test[=TITLE] (spaces_menu.h), 12 s
  // after the window opens, then the menu again 3 s later.
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          "bro-spaces-menu-test")) {
    const std::string title =
        base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
            "bro-spaces-menu-test");
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, base::BindOnce(&TestSpacesMenu, title), base::Seconds(12));
    if (!title.empty()) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE, base::BindOnce(&TestSpacesMenu, std::string()),
          base::Seconds(15));
    }
  }
  // Bro › À propos de Bro: Bro's own window.
  SetAboutWindowShower(base::BindRepeating(&ShowAboutWindow));
  // Links from other apps: Little Bro, or a Space by the link rules.
  SetExternalLinksHandler(base::BindRepeating(&RouteExternalLinks));
  if (!HasDefaultBrowserPromptHandler()) {
    // Chromium's default browser prompt: the prototype's card, over the
    // window last used.
    SetDefaultBrowserPromptHandler(
        base::BindRepeating([](base::OnceClosure declined) {
          BrowserWindowInterface* window =
              GetLastActiveBrowserWindowInterfaceWithAnyProfile();
          if (!window || !FromWindow(window)) {
            return false;
          }
          DefaultBrowserCard::Show(window, std::move(declined));
          return true;
        }));
    // Chromium's "default PDF viewer" infobar: the same card.
    SetDefaultPdfPromptHandler(
        base::BindRepeating([](base::OnceClosure declined) {
          BrowserWindowInterface* window =
              GetLastActiveBrowserWindowInterfaceWithAnyProfile();
          if (!window || !FromWindow(window)) {
            return false;
          }
          DefaultBrowserCard::Show(window, std::move(declined),
                                   DefaultBrowserCard::Kind::kPdf);
          return true;
        }));
  }
  // Development aid: --bro-default-browser-test[=done|pdf] shows the default
  // browser card (its confirmation, the PDF one) after 4 s.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-default-browser-test") &&
      Controllers().size() == 1) {
    const std::string test =
        command_line->GetSwitchValueASCII("bro-default-browser-test");
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpacesController> self, std::string test) {
              if (!self) {
                return;
              }
              if (test == "done") {
                DefaultBrowserCard::ShowDoneForTest(self->browser_);
              } else {
                DefaultBrowserCard::Show(
                    self->browser_, base::DoNothing(),
                    test == "pdf" ? DefaultBrowserCard::Kind::kPdf
                                  : DefaultBrowserCard::Kind::kBrowser);
              }
            },
            weak_factory_.GetWeakPtr(), test),
        base::Seconds(4));
  }
  // Development aid: --bro-bring-test=S[:last], S seconds after the first
  // window opens, it chooses the first (or last) of today's tabs listed
  // from another window (as a click on its row), and logs where each tab is
  // then.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-bring-test") && Controllers().size() == 1) {
    const std::string value =
        command_line->GetSwitchValueASCII("bro-bring-test");
    int seconds = 0;
    base::StringToInt(value.substr(0, value.find(':')), &seconds);
    const bool last = value.ends_with(":last");
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpacesController> self, bool last) {
              if (!self) {
                return;
              }
              LogTabsForTest("bring-test", "avant");
              tabs::TabInterface* chosen = nullptr;
              for (tabs::TabInterface* tab : self->SharedTodayTabs()) {
                if (OwnerOf(tab) != self.get()) {
                  chosen = tab;
                  if (!last) {
                    break;
                  }
                }
              }
              if (chosen) {
                self->ActivateTab(chosen);
              }
              LogTabsForTest("bring-test", "après");
            },
            weak_factory_.GetWeakPtr(), last),
        base::Seconds(seconds));
  }
  // Development aid: --bro-split-favorite-test=S:ID[:other|:sleep], S
  // seconds after the first window opens, the favorite ID's 2nd and 3rd pages
  // go to a new window (other) or to sleep (sleep); 3 s later, "Show side by
  // side" (SplitFavorite); every window's pages are logged before and 5 s
  // after.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-split-favorite-test") &&
      Controllers().size() == 1) {
    const std::vector<std::string> parts = base::SplitString(
        command_line->GetSwitchValueASCII("bro-split-favorite-test"), ":",
        base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
    int seconds = 0;
    base::StringToInt(parts[0], &seconds);
    const std::string id = parts.size() > 1 ? parts[1] : "f1";
    const std::string mode = parts.size() > 2 ? parts[2] : "";
    auto log = [](const char* when) {
      for (const auto& [window, c] : Controllers()) {
        std::string pages;
        for (int i = 0; i < c->model_->count(); ++i) {
          content::WebContents* contents = c->model_->GetWebContentsAt(i);
          tabs::TabInterface* tab = c->model_->GetTabAtIndex(i);
          pages += " ";
          pages += contents->GetVisibleURL().path();
          if (tab->IsSplit()) {
            pages += "[split]";
          }
          if (c->IsActiveTab(tab)) {
            pages += "[active]";
          }
          if (contents->GetController().NeedsReload() ||
              contents->GetLastCommittedURL().is_empty()) {
            pages += "[pas chargée]";
          }
          if (c->StateOf(tab).sleeping) {
            pages += "[endormie]";
          }
        }
        LOG(ERROR) << "Bro split-favorite-test " << when << ": fenêtre "
                   << window->GetSessionID().id() << ":" << pages;
      }
    };
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpacesController> self, std::string id,
               std::string mode, decltype(log) log) {
              if (!self) {
                return;
              }
              std::vector<tabs::TabInterface*> pages =
                  self->TabsForFavorite(id);
              if (pages.size() > 3 && mode == "other") {
                if (BrowserWindowInterface* second =
                        self->MoveToNewWindow(pages[3])) {
                  self->MoveToWindow(pages[2], second);
                  self->MoveToWindow(pages[1], second);
                }
                self->browser_->GetWindow()->Activate();
              } else if (pages.size() > 2 && mode == "sleep") {
                self->SleepTab(pages[1]);
                self->SleepTab(pages[2]);
              }
              log("avant");
              base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
                  FROM_HERE,
                  base::BindOnce(
                      [](base::WeakPtr<SpacesController> self, std::string id,
                         decltype(log) log) {
                        if (!self) {
                          return;
                        }
                        self->SplitFavorite(id);
                        log("split");
                        base::SequencedTaskRunner::GetCurrentDefault()
                            ->PostDelayedTask(FROM_HERE,
                                              base::BindOnce(log, "après"),
                                              base::Seconds(5));
                      },
                      self, id, log),
                  base::Seconds(3));
            },
            weak_factory_.GetWeakPtr(), id, mode, log),
        base::Seconds(seconds));
  }
  // Development aid: --bro-topics-test=S, S seconds after the first window
  // opens, today's last two tabs make the group "Groupe" (as "Ranger"),
  // then the lists are logged every 4 s, 6 times.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-topics-test") && Controllers().size() == 1) {
    const std::string value =
        command_line->GetSwitchValueASCII("bro-topics-test");
    int seconds = 0;
    base::StringToInt(value.substr(0, value.find(':')), &seconds);
    // ":mix": today's tabs in three groups, one tab in each in turn (as a
    // "Ranger" whose groups were apart in the list); ":raw" the same, the
    // list left as it was (as windows restored one after the other).
    const bool mix = value.ends_with(":mix") || value.ends_with(":raw");
    const bool raw = value.ends_with(":raw");
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpacesController> self, bool mix, bool raw) {
              if (!self) {
                return;
              }
              const std::vector<tabs::TabInterface*> today =
                  self->SharedTodayTabs();
              if (mix) {
                std::vector<std::pair<std::string,
                                      std::vector<tabs::TabInterface*>>>
                    groups = {{"Alpha", {}}, {"Beta", {}}, {"Gamma", {}}};
                for (size_t i = 0; i < today.size(); ++i) {
                  groups[i % 3].second.push_back(today[i]);
                  if (raw) {
                    self->SetTabTopicValue(today[i], groups[i % 3].first);
                  }
                }
                if (raw) {
                  self->NotifyChanged();
                } else {
                  self->SetTopics(groups);
                }
              } else if (today.size() >= 2) {
                self->SetTopics({{"Groupe",
                                  {today[today.size() - 2], today.back()}}});
              }
              LogTabsForTest("topics-test", "rangé");
            },
            weak_factory_.GetWeakPtr(), mix, raw),
        base::Seconds(seconds));
    for (int k = 1; k <= 6; ++k) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE, base::BindOnce([] {
            LogTabsForTest("topics-test", "ensuite");
          }),
          base::Seconds(seconds + 4 * k));
    }
  }
  // Development aid: --bro-import-test=Chrome (or Arc, Zen…) imports all Bro
  // can from that browser after 3 s, and logs what came in. Only
  // with --bro-import-root, from a made-up one.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-import-test") &&
      Controllers().size() == 1) {
    StartImportTest(weak_factory_.GetWeakPtr(),
                    command_line->GetSwitchValueASCII("bro-import-test"));
  }
  PrefService* prefs = profile()->GetPrefs();
  spaces_ = spaces::LoadSpaces(prefs);
  // The one option of before: every Space with its own favorites.
  if (prefs->GetBoolean(spaces::kFavoritesPerSpacePref)) {
    for (spaces::Space& space : spaces_) {
      space.own_favorites = true;
    }
    spaces::SaveSpaces(prefs, spaces_);
    prefs->ClearPref(spaces::kFavoritesPerSpacePref);
  }
  // A deleted Space's data leaves the disk at the next start: once per
  // profile and run, before its tabs load.
  static base::NoDestructor<std::set<std::string>> cleaned;
  if (cleaned->insert(profile()->GetPath().value()).second) {
    std::vector<std::string> partitions;
    for (const spaces::Space& space : spaces_) {
      partitions.push_back(space.partition);
    }
    // Those left when the Spaces came to share the profile's sign-ins stay
    // until their cookies have joined it.
    std::vector<std::string> to_merge;
    for (const base::Value& partition :
         prefs->GetList(spaces::kPartitionsToMergePref)) {
      if (partition.is_string()) {
        to_merge.push_back(partition.GetString());
        partitions.push_back(partition.GetString());
      }
    }
    spaces::RemoveUnusedPartitions(profile()->GetPath(), partitions);
    if (!to_merge.empty()) {
      spaces::MergeSignIns(
          profile(), to_merge,
          base::BindOnce(
              [](base::WeakPtr<Profile> profile) {
                if (!profile) {
                  return;
                }
                profile->GetPrefs()->ClearPref(
                    spaces::kPartitionsToMergePref);
                // The pages loaded meanwhile see the sign-ins.
                ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
                    [&](BrowserWindowInterface* window) {
                      if (window->GetProfile() != profile.get()) {
                        return true;
                      }
                      TabStripModel* model = window->GetTabStripModel();
                      for (int i = 0; i < model->count(); ++i) {
                        content::NavigationController& controller =
                            model->GetWebContentsAt(i)->GetController();
                        if (!controller.NeedsReload() &&
                            controller.GetLastCommittedEntry() &&
                            controller.GetLastCommittedEntry()
                                ->GetURL()
                                .SchemeIsHTTPOrHTTPS()) {
                          controller.Reload(content::ReloadType::NORMAL,
                                            /*check_for_repost=*/true);
                        }
                      }
                      return true;
                    });
              },
              profile()->GetWeakPtr()));
    }
  }
  active_space_id_ = spaces_.front().id;
  SaveActiveSpace();
  // iCloud sync with the iPhone, once per profile; iCloud Passwords'
  // helper and the other apps' (1Password…), once per run.
  sync::BroSyncService::EnsureForProfile(profile());
  PageWatcher::EnsureForProfile(profile());
  Invites::EnsureForProfile(profile());
  sync::EnsureICloudPasswordsHost();
  EnsureNativeMessagingHosts();
  pref_registrar_.Init(prefs);
  pref_registrar_.Add(
      spaces::kSpacesPref,
      base::BindRepeating(&SpacesController::OnSpacesPrefChanged,
                          base::Unretained(this)));
  // The rows' short titles (short_titles.h), turned on or off.
  pref_registrar_.Add(spaces::kAiShortTitlesPref,
                      base::BindRepeating(&SpacesController::NotifyChanged,
                                          base::Unretained(this)));
  ai_subscription_ = ai::WatchAvailability(base::BindRepeating(
      &SpacesController::NotifyChanged, base::Unretained(this)));
  // Automatic update checks, as the user chose (every window: the last one
  // to read the pref sets the one checker, the same way).
  auto apply_update_choice = [](PrefService* prefs) {
    UpdateChecker::Get().SetAutomatic(
        prefs->GetBoolean(spaces::kCheckForUpdatesPref));
  };
  apply_update_choice(prefs);
  pref_registrar_.Add(spaces::kCheckForUpdatesPref,
                      base::BindRepeating(apply_update_choice, prefs));
  // The user's shortcuts, then Little Bro's (⌥⌘N) from any app, while it is
  // on.
  if (!profile()->IsOffTheRecord()) {
    shortcuts::ShortcutService::Get().Load(prefs);
    ApplyLittleBroHotKey(prefs);
    pref_registrar_.Add(spaces::kLittleBroPref,
                        base::BindRepeating(&ApplyLittleBroHotKey, prefs));
  }
  // New tabs open in the shown Space's profile.
  profiles::SetNewTabProfile(
      browser_, base::BindRepeating(&SpacesController::NewTabProfile,
                                    base::Unretained(this)));
  // The sidebar's archive box follows the archive (every window adds to it).
  pref_registrar_.Add(spaces::kArchivePref,
                      base::BindRepeating(&SpacesController::NotifyChanged,
                                          base::Unretained(this)));
  all_favorites_ = spaces::LoadFavorites(prefs);
  MergeDuplicateFavorites();
  UpdateGridFavorites();
  pref_registrar_.Add(
      spaces::kFavoritesPref,
      base::BindRepeating(&SpacesController::OnFavoritesPrefChanged,
                          base::Unretained(this)));

  // Tabs already in the window (normally none: the sidebar is created first).
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    SetTabValue(tab, kSpaceKey,
                spaces::GetTabValue(tab->GetHandle(), kSpaceKey)
                    .value_or(active_space_id_));
  }
  model_->AddObserver(this);
  spaces::AddObserver(this);
  if (auto* source = resource_coordinator::GetTabLifecycleUnitSource()) {
    source->AddLifecycleObserver(this);
  }
  // Idle tabs freeze, then sleep: checked every minute.
  // Every 5 s with --bro-archive-after-seconds or --bro-idle-seconds (tests).
  const base::TimeDelta check_every =
      base::CommandLine::ForCurrentProcess()->HasSwitch(
          "bro-archive-after-seconds") ||
              TestIdleTimes().freeze
          ? base::Seconds(5)
          : base::Minutes(1);
  sleep_timer_.Start(FROM_HERE, check_every,
                     base::BindRepeating(
                         [](SpacesController* controller) {
                           controller->ArchiveIdleTabs();
                           controller->UpdateFreezingVotes();
                           controller->PutIdleTabsToSleep();
                         },
                         base::Unretained(this)));
  MemoryWatch::Get().AddObserver(this);
  SetTabNavigationDelegate(browser_, this);
  window_inactive_subscription_ = browser_->RegisterDidBecomeInactive(
      base::BindRepeating(
          [](base::WeakPtr<SpacesController> controller,
             BrowserWindowInterface*) {
            // After a moment: this window's menus and command bar take the
            // focus too, and are not leaving it.
            base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
                FROM_HERE,
                base::BindOnce(&SpacesController::WindowLeft, controller,
                               /*force=*/false),
                base::Milliseconds(300));
          },
          weak_factory_.GetWeakPtr()));
  window_active_subscription_ = browser_->RegisterDidBecomeActive(
      base::BindRepeating(
          [](SpacesController* controller, BrowserWindowInterface*) {
            controller->WindowReturned();
          },
          base::Unretained(this)));
}

SpacesController::~SpacesController() {
  profiles::SetNewTabProfile(browser_, profiles::IdProvider());
  // The other windows listed this one's tabs: once it is gone, again.
  std::vector<base::WeakPtr<SpacesController>> others;
  for (SpacesController* window : ProfileWindows()) {
    if (window != this) {
      others.push_back(window->GetWeakPtr());
    }
  }
  if (!others.empty()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](std::vector<base::WeakPtr<SpacesController>> windows) {
              for (const auto& window : windows) {
                if (window) {
                  window->on_changed_.Notify();
                }
              }
            },
            std::move(others)));
  }
  Controllers().erase(browser_);
  MemoryWatch::Get().RemoveObserver(this);
  SetTabNavigationDelegate(browser_, nullptr);
  if (auto* source = resource_coordinator::GetTabLifecycleUnitSource()) {
    source->RemoveLifecycleObserver(this);
  }
  spaces::RemoveObserver(this);
  model_->RemoveObserver(this);
}

Profile* SpacesController::profile() {
  return browser_->GetProfile();
}

Profile* SpacesController::active_profile() {
  return profiles::Get(profile(), active_space().profile);
}

const spaces::Space& SpacesController::active_space() const {
  for (const spaces::Space& space : spaces_) {
    if (space.id == active_space_id_) {
      return space;
    }
  }
  return spaces_.front();
}

spaces::Space& SpacesController::mutable_active_space() {
  return const_cast<spaces::Space&>(active_space());
}

std::vector<tabs::TabInterface*> SpacesController::VisibleTabs() const {
  return VisibleTabsOf(active_space_id_);
}

std::vector<tabs::TabInterface*> SpacesController::VisibleTabsOf(
    const std::string& space_id) const {
  std::vector<tabs::TabInterface*> tabs;
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (SpaceOf(tab) == space_id && !IsFavoriteTab(tab) && !IsHomeTab(tab)) {
      tabs.push_back(tab);
    }
  }
  return tabs;
}

std::vector<tabs::TabInterface*> SpacesController::TodayTabs() const {
  return TodayTabsOf(active_space_id_);
}

std::vector<tabs::TabInterface*> SpacesController::TodayTabsOf(
    const std::string& space_id) const {
  auto space = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  std::vector<tabs::TabInterface*> today;
  for (tabs::TabInterface* tab : VisibleTabsOf(space_id)) {
    std::optional<std::string> entry =
        spaces::GetTabValue(tab->GetHandle(), kPinnedKey);
    if (!entry || space == spaces_.end() ||
        !spaces::FindEntry(space->pinned, *entry)) {
      today.push_back(tab);
    }
  }
  return today;
}

// static
SpacesController* SpacesController::OwnerOf(const tabs::TabInterface* tab) {
  return tab ? FromWindow(const_cast<BrowserWindowInterface*>(
                   tab->GetBrowserWindowInterface()))
             : nullptr;
}

std::vector<SpacesController*> SpacesController::ProfileWindows() const {
  std::vector<SpacesController*> windows =
      ForProfile(const_cast<SpacesController*>(this)->profile());
  std::ranges::sort(windows, {}, [](SpacesController* c) {
    return c->browser_->GetSessionID().id();
  });
  return windows;
}

namespace {

// Today's tabs of a profile's windows in one order (as in Arc, one list in
// every window): a tab keeps its place when it goes to another window.
std::vector<tabs::TabHandle>& SharedOrder(const Profile* profile) {
  static base::NoDestructor<
      std::map<const Profile*, std::vector<tabs::TabHandle>>>
      orders;
  return (*orders)[profile];
}

// Where `tab` is in `order`: its end when it is not in it.
size_t RankIn(const std::vector<tabs::TabHandle>& order,
              const tabs::TabInterface* tab) {
  return static_cast<size_t>(std::ranges::find(order, tab->GetHandle()) -
                             order.begin());
}

}  // namespace

// static
void SpacesController::LogTabsForTest(const char* test, const char* when) {
  for (const auto& [window, c] : Controllers()) {
    std::string tabs;
    for (int i = 0; i < c->model_->count(); ++i) {
      tabs += " ";
      tabs += c->model_->GetWebContentsAt(i)->GetVisibleURL().host();
    }
    std::string listed;
    for (tabs::TabInterface* tab : c->SharedTodayTabs()) {
      listed += " ";
      listed += tab->GetContents()->GetVisibleURL().host();
      if (const std::string topic = c->TopicOf(tab); !topic.empty()) {
        listed += "[" + topic + "]";
      }
    }
    LOG(ERROR) << "Bro " << test << " " << when << ": fenêtre "
               << window->GetSessionID().id() << ":" << tabs
               << " (listés :" << listed << ")";
  }
}

std::vector<tabs::TabInterface*> SpacesController::SharedTodayTabs() const {
  std::vector<tabs::TabInterface*> tabs;
  for (SpacesController* window : ProfileWindows()) {
    std::ranges::copy(window->TodayTabsOf(active_space_id_),
                      std::back_inserter(tabs));
  }
  // In the list's order (a tab not in it yet: after, in its strip's order).
  const std::vector<tabs::TabHandle>& order =
      SharedOrder(const_cast<SpacesController*>(this)->profile());
  std::ranges::stable_sort(tabs, {}, [&](const tabs::TabInterface* tab) {
    return RankIn(order, tab);
  });
  return tabs;
}

bool SpacesController::IsTodayTab(const tabs::TabInterface* tab) const {
  if (IsFavoriteTab(tab) || IsHomeTab(tab)) {
    return false;
  }
  auto space = std::ranges::find(spaces_, SpaceOf(tab), &spaces::Space::id);
  std::optional<std::string> entry =
      spaces::GetTabValue(tab->GetHandle(), kPinnedKey);
  return !entry || space == spaces_.end() ||
         !spaces::FindEntry(space->pinned, *entry);
}

void SpacesController::TakePlace(tabs::TabInterface* tab) {
  std::vector<tabs::TabHandle>& order = SharedOrder(profile());
  if (std::ranges::contains(order, tab->GetHandle())) {
    // Come from another window: it keeps its place.
    return;
  }
  size_t at = 0;
  for (int i = model_->GetIndexOfTab(tab) - 1; i >= 0; --i) {
    tabs::TabInterface* before = model_->GetTabAtIndex(i);
    if (!IsTodayTab(before)) {
      continue;
    }
    if (const size_t rank = RankIn(order, before); rank < order.size()) {
      at = rank + 1;
      break;
    }
  }
  order.insert(order.begin() + at, tab->GetHandle());
}

void SpacesController::TakePlaces() {
  for (int i = 0; i < model_->count(); ++i) {
    TakePlace(model_->GetTabAtIndex(i));
  }
}

void SpacesController::RePlace(tabs::TabInterface* tab) {
  std::erase(SharedOrder(profile()), tab->GetHandle());
  TakePlace(tab);
}

void SpacesController::PlaceNextTo(tabs::TabInterface* tab,
                                   tabs::TabInterface* anchor,
                                   bool after) {
  for (SpacesController* window : ProfileWindows()) {
    window->TakePlaces();
  }
  auto pages_of = [&](tabs::TabInterface* t) {
    std::vector<tabs::TabInterface*> pages = SplitTabsOf(t);
    if (pages.empty()) {
      pages.push_back(t);
    }
    return pages;
  };
  std::vector<tabs::TabHandle>& order = SharedOrder(profile());
  std::vector<tabs::TabHandle> moving;
  for (tabs::TabInterface* page : pages_of(tab)) {
    moving.push_back(page->GetHandle());
  }
  std::erase_if(order, [&](tabs::TabHandle handle) {
    return std::ranges::contains(moving, handle);
  });
  std::optional<size_t> low, high;
  for (tabs::TabInterface* page : pages_of(anchor)) {
    if (const size_t rank = RankIn(order, page); rank < order.size()) {
      low = std::min(low.value_or(rank), rank);
      high = std::max(high.value_or(rank), rank);
    }
  }
  const size_t at = !low ? order.size() : after ? *high + 1 : *low;
  order.insert(order.begin() + at, moving.begin(), moving.end());
}

void SpacesController::ArrangeStrip() {
  TakePlaces();
  const std::vector<tabs::TabHandle>& order = SharedOrder(profile());
  // Today's tabs of every Space (a split once, its first page).
  std::vector<tabs::TabInterface*> units;
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    const std::vector<tabs::TabInterface*> pages = SplitTabsOf(tab);
    if (IsTodayTab(tab) && (pages.empty() || pages.front() == tab)) {
      units.push_back(tab);
    }
  }
  std::vector<tabs::TabInterface*> sorted = units;
  std::ranges::stable_sort(sorted, {}, [&](const tabs::TabInterface* tab) {
    return RankIn(order, tab);
  });
  if (sorted == units) {
    return;
  }
  base::AutoReset<bool> arranging(&arranging_, true);
  MoveInStrip(sorted.front(), units.front(), /*after=*/false);
  for (size_t i = 1; i < sorted.size(); ++i) {
    MoveInStrip(sorted[i], sorted[i - 1], /*after=*/true);
  }
}

void SpacesController::ArrangeStrips() {
  for (SpacesController* window : ProfileWindows()) {
    window->ArrangeStrip();
  }
  NotifyChanged();
}

void SpacesController::PlaceBeforeGroups(tabs::TabHandle handle) {
  tabs::TabInterface* tab = handle.Get();
  if (!tab || OwnerOf(tab) != this || !TopicOf(tab).empty()) {
    return;
  }
  const std::vector<tabs::TabInterface*> today = SharedTodayTabs();
  auto self = std::ranges::find(today, tab);
  auto grouped = std::find_if(today.begin(), self, [&](tabs::TabInterface* t) {
    return !TopicOf(t).empty();
  });
  if (self != today.end() && grouped != self) {
    MoveTabNextTo(tab, *grouped, /*after=*/false);
  }
}

std::vector<tabs::TabInterface*> SpacesController::SharedVisibleTabs() const {
  std::vector<tabs::TabInterface*> tabs;
  for (SpacesController* window : ProfileWindows()) {
    std::ranges::copy(window->VisibleTabsOf(active_space_id_),
                      std::back_inserter(tabs));
  }
  return tabs;
}

tabs::TabInterface* SpacesController::SharedTabForEntry(
    const std::string& entry_id) const {
  if (tabs::TabInterface* tab = TabForEntry(entry_id)) {
    return tab;
  }
  for (SpacesController* window : ProfileWindows()) {
    if (window != this) {
      if (tabs::TabInterface* tab = window->TabForEntry(entry_id)) {
        return tab;
      }
    }
  }
  return nullptr;
}

std::vector<tabs::TabInterface*> SpacesController::SharedTabsForFavorite(
    const std::string& favorite_id) const {
  std::vector<tabs::TabInterface*> tabs;
  for (SpacesController* window : ProfileWindows()) {
    std::ranges::copy(window->TabsForFavorite(favorite_id),
                      std::back_inserter(tabs));
  }
  return tabs;
}

tabs::TabInterface* SpacesController::SharedTabForFavorite(
    const std::string& favorite_id) const {
  // The one this window shows (or chose last), else the one another window
  // shows.
  if (tabs::TabInterface* tab = TabForFavorite(favorite_id)) {
    return tab;
  }
  for (SpacesController* window : ProfileWindows()) {
    if (window != this) {
      if (tabs::TabInterface* tab = window->TabForFavorite(favorite_id)) {
        return tab;
      }
    }
  }
  return nullptr;
}

void SpacesController::BringHere(tabs::TabInterface* tab) {
  SpacesController* owner = OwnerOf(tab);
  if (!owner || owner == this) {
    return;
  }
  // The window it leaves stays open: its Space's empty page when the tab
  // (with its split) was all it had.
  const size_t moving = tab->IsSplit() ? owner->SplitTabsOf(tab).size() : 1;
  if (static_cast<size_t>(owner->model_->count()) <= moving) {
    owner->ShowSpaceHome();
  }
  owner->MoveToWindow(tab, browser_);
}

tabs::TabInterface* SpacesController::TabForEntry(
    const std::string& entry_id) const {
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (spaces::GetTabValue(tab->GetHandle(), kPinnedKey) == entry_id) {
      return tab;
    }
  }
  return nullptr;
}

tabs::TabInterface* SpacesController::TabForFavorite(
    const std::string& favorite_id) const {
  const std::vector<tabs::TabInterface*> tabs = TabsForFavorite(favorite_id);
  if (tabs.empty()) {
    return nullptr;
  }
  if (auto shown = favorite_shown_.find(favorite_id);
      shown != favorite_shown_.end() &&
      std::ranges::contains(tabs, shown->second.Get())) {
    return shown->second.Get();
  }
  return tabs.front();
}

std::vector<tabs::TabInterface*> SpacesController::TabsForFavorite(
    const std::string& favorite_id) const {
  // A tab joining a favorite moves after its others: the strip's order is
  // the order they joined (or were put in: MoveFavoriteTab).
  std::vector<tabs::TabInterface*> tabs;
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (spaces::GetTabValue(tab->GetHandle(), kFavoriteKey) == favorite_id) {
      tabs.push_back(tab);
    }
  }
  return tabs;
}

bool SpacesController::IsFavoriteTab(const tabs::TabInterface* tab) const {
  return FavoriteOf(tab) != nullptr;
}

bool SpacesController::IsPinnedTab(const tabs::TabInterface* tab) const {
  const std::optional<std::string> id =
      spaces::GetTabValue(tab->GetHandle(), kPinnedKey);
  return id && !id->empty();
}

const spaces::Favorite* SpacesController::FavoriteOf(
    const tabs::TabInterface* tab) const {
  std::optional<std::string> id =
      spaces::GetTabValue(tab->GetHandle(), kFavoriteKey);
  if (!id || id->empty()) {
    return nullptr;
  }
  auto it = std::ranges::find(all_favorites_, *id, &spaces::Favorite::id);
  // A list no Space shows: not favorites now.
  return it != all_favorites_.end() && IsShownFavoriteList(it->space_id)
             ? &*it
             : nullptr;
}

bool SpacesController::IsGridFavoriteTab(const tabs::TabInterface* tab) const {
  std::optional<std::string> id =
      spaces::GetTabValue(tab->GetHandle(), kFavoriteKey);
  return id && std::ranges::contains(favorites_, *id, &spaces::Favorite::id);
}

bool SpacesController::IsSharedFavoriteTab(
    const tabs::TabInterface* tab) const {
  const spaces::Favorite* favorite = FavoriteOf(tab);
  return favorite && !HasSpace(favorite->space_id);
}

void SpacesController::OpenFavorite(const std::string& favorite_id) {
  if (tabs::TabInterface* tab = SharedTabForFavorite(favorite_id)) {
    const std::vector<tabs::TabInterface*> tabs =
        SharedTabsForFavorite(favorite_id);
    const bool split = ActiveTab() && ActiveTab()->IsSplit();
    if (IsActiveTab(tab) && tabs.size() > 1 && !split) {
      // Shown already: the next one.
      const size_t index =
          static_cast<size_t>(std::ranges::find(tabs, tab) - tabs.begin());
      ShowFavoriteTab(favorite_id, (index + 1) % tabs.size());
      return;
    }
    ActivateTab(tab);
    return;
  }
  auto it = std::ranges::find(favorites_, favorite_id, &spaces::Favorite::id);
  if (it == favorites_.end()) {
    return;
  }
  content::WebContents* contents = chrome::AddSelectedTabWithURL(
      browser_, GURL(it->url), ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  if (tabs::TabInterface* tab =
          contents ? tabs::TabInterface::MaybeGetFromContents(contents)
                   : nullptr) {
    SetTabValue(tab, kFavoriteKey, favorite_id);
  }
}

void SpacesController::ShowFavoriteTab(const std::string& favorite_id,
                                       size_t index) {
  const std::vector<tabs::TabInterface*> tabs =
      SharedTabsForFavorite(favorite_id);
  if (index < tabs.size()) {
    favorite_shown_[favorite_id] = tabs[index]->GetHandle();
    ActivateTab(tabs[index]);
    NotifyChanged();
  }
}

void SpacesController::MoveFavoriteTab(const std::string& favorite_id,
                                       size_t from,
                                       size_t to) {
  const std::vector<tabs::TabInterface*> tabs =
      SharedTabsForFavorite(favorite_id);
  if (from >= tabs.size() || to >= tabs.size() || from == to) {
    return;
  }
  // Its order is its strip's: next to the one whose place it takes.
  tabs::TabInterface* tab = tabs[from];
  tabs::TabInterface* anchor = tabs[to];
  SpacesController* owner = OwnerOf(tab);
  if (!owner || owner != OwnerOf(anchor)) {
    return;
  }
  owner->MoveInStrip(tab, anchor, /*after=*/to > from);
  NotifyChanged();
}

void SpacesController::CloseFavoriteTab(const std::string& favorite_id,
                                        std::optional<size_t> index) {
  const std::vector<tabs::TabInterface*> tabs =
      SharedTabsForFavorite(favorite_id);
  tabs::TabInterface* tab =
      index ? (*index < tabs.size() ? tabs[*index] : nullptr)
            : SharedTabForFavorite(favorite_id);
  if (!tab) {
    return;
  }
  if (tab == SharedTabForFavorite(favorite_id) && tabs.size() > 1) {
    const size_t at =
        static_cast<size_t>(std::ranges::find(tabs, tab) - tabs.begin());
    tabs::TabInterface* next = tabs[at + 1 < tabs.size() ? at + 1 : at - 1];
    favorite_shown_[favorite_id] = next->GetHandle();
    // Before it goes, so that the strip does not pick another page.
    if (IsActiveTab(tab) && !tab->IsSplit()) {
      ActivateTab(next);
    }
  }
  CloseTab(tab);
  NotifyChanged();
}

bool SpacesController::CanGroupIntoFavorite(const std::string& favorite_id,
                                            tabs::TabInterface* tab) const {
  auto favorite =
      std::ranges::find(favorites_, favorite_id, &spaces::Favorite::id);
  return favorite != favorites_.end() && tab && !IsFavoriteTab(tab) &&
         !tab->IsSplit() &&
         model_->GetIndexOfTab(tab) != TabStripModel::kNoTab;
}

void SpacesController::OpenInFavorite(const std::string& favorite_id,
                                      const GURL& url) {
  if (!std::ranges::contains(favorites_, favorite_id, &spaces::Favorite::id)) {
    return;
  }
  content::WebContents* contents = chrome::AddSelectedTabWithURL(
      browser_, url, ui::PAGE_TRANSITION_TYPED);
  if (tabs::TabInterface* tab =
          contents ? tabs::TabInterface::MaybeGetFromContents(contents)
                   : nullptr) {
    AddToFavorite(favorite_id, tab);
  }
}

void SpacesController::GroupIntoFavorite(const std::string& favorite_id,
                                         tabs::TabInterface* tab) {
  if (CanGroupIntoFavorite(favorite_id, tab)) {
    AddToFavorite(favorite_id, tab);
  }
}

void SpacesController::AddToFavorite(const std::string& favorite_id,
                                     tabs::TabInterface* tab,
                                     bool show) {
  std::vector<tabs::TabInterface*> tabs = TabsForFavorite(favorite_id);
  // A pinned site keeps its place, closed; the tab leaves its Space.
  SetTabValue(tab, kPinnedKey, "");
  SetTabValue(tab, kFavoriteKey, favorite_id);
  if (!tabs.empty()) {
    const int last = model_->GetIndexOfTab(tabs.back());
    const int index = model_->GetIndexOfTab(tab);
    model_->MoveWebContentsAt(index, index < last ? last : last + 1,
                              /*select_after_move=*/false);
  }
  if (show) {
    favorite_shown_[favorite_id] = tab->GetHandle();
    ActivateTab(tab);
  }
  NotifyChanged();
}

void SpacesController::GroupWithOpener(tabs::TabHandle tab_handle,
                                       tabs::TabHandle opener_handle,
                                       int tries) {
  tabs::TabInterface* tab = tab_handle.Get();
  tabs::TabInterface* opener = opener_handle.Get();
  if (!tab || !opener || !IsFavoriteTab(opener) || IsFavoriteTab(tab) ||
      tab->IsSplit()) {
    return;
  }
  // window.open() starts blank: its address comes a moment later.
  const GURL url = tab->GetContents()->GetVisibleURL();
  if ((url.is_empty() || url.IsAboutBlank()) && tries > 0) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&SpacesController::GroupWithOpener,
                       weak_factory_.GetWeakPtr(), tab_handle, opener_handle,
                       tries - 1),
        base::Milliseconds(200));
    return;
  }
  const std::string id =
      *spaces::GetTabValue(opener->GetHandle(), kFavoriteKey);
  auto favorite = std::ranges::find(favorites_, id, &spaces::Favorite::id);
  if (favorite == favorites_.end() ||
      !net::registry_controlled_domains::SameDomainOrHost(
          GURL(favorite->url), url,
          net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES)) {
    return;
  }
  AddToFavorite(id, tab, /*show=*/IsActiveTab(tab));
}

void SpacesController::SplitFavorite(const std::string& favorite_id) {
  // Its pages in every window (the ones its menu lists).
  std::vector<tabs::TabInterface*> tabs = SharedTabsForFavorite(favorite_id);
  if (tabs.size() < 2 ||
      std::ranges::any_of(tabs, [](tabs::TabInterface* t) {
        return t->IsSplit();
      })) {
    return;
  }
  // At most a split's pages: the first ones of its list (its menu orders
  // them).
  if (tabs.size() > kMaxSplitPages) {
    tabs.resize(kMaxSplitPages);
  }
  // Those another window has come here first.
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : tabs) {
    handles.push_back(tab->GetHandle());
  }
  for (const tabs::TabHandle& handle : handles) {
    if (tabs::TabInterface* tab = handle.Get(); tab && OwnerOf(tab) != this) {
      BringHere(tab);
    }
  }
  tabs.clear();
  for (const tabs::TabHandle& handle : handles) {
    tabs::TabInterface* tab = handle.Get();
    if (!tab || OwnerOf(tab) != this) {
      return;
    }
    tabs.push_back(tab);
  }
  SplitInOrder(tabs,
               split_tabs::SplitTabVisualData(
                   split_tabs::SplitTabLayout::kSideBySide),
               tabs[0]);
  // The split shows: its page the favorite showed, else its first.
  tabs::TabInterface* shown = TabForFavorite(favorite_id);
  ActivateTab(std::ranges::contains(tabs, shown) ? shown : tabs[0]);
}

void SpacesController::UngroupFavorite(const std::string& favorite_id) {
  std::vector<tabs::TabInterface*> tabs = TabsForFavorite(favorite_id);
  if (tabs.size() < 2) {
    return;
  }
  if (tabs[0]->IsSplit()) {
    Unsplit(tabs[0]);
  }
  for (size_t i = 1; i < tabs.size(); ++i) {
    SetTabValue(tabs[i], kFavoriteKey, "");
    SetTabValue(tabs[i], kSpaceKey, active_space_id_);
  }
  favorite_shown_.erase(favorite_id);
  NotifyChanged();
}

void SpacesController::CloseSleepingFavoriteTabs(
    const std::string& favorite_id) {
  std::vector<tabs::TabInterface*> tabs = TabsForFavorite(favorite_id);
  for (size_t i = 1; i < tabs.size(); ++i) {
    if (StateOf(tabs[i]).sleeping) {
      CloseTab(tabs[i]);
    }
  }
}

void SpacesController::CloseOtherFavoriteTabs(const std::string& favorite_id) {
  tabs::TabInterface* shown = TabForFavorite(favorite_id);
  for (tabs::TabInterface* tab : TabsForFavorite(favorite_id)) {
    if (tab != shown) {
      CloseTab(tab);
    }
  }
}

void SpacesController::AddFavorite(tabs::TabInterface* tab,
                                   std::optional<size_t> index) {
  content::WebContents* contents = tab->GetContents();
  const GURL url = contents->GetLastCommittedURL();
  if (!url.is_valid() || url.is_empty() || IsFavoriteTab(tab)) {
    return;
  }
  if (tab->IsSplit()) {
    RemoveFromSplit(tab);
  }
  spaces::Favorite favorite = spaces::MakeFavorite(
      base::UTF16ToUTF8(contents->GetTitle()), url.spec());
  const std::string id = favorite.id;
  favorites_.insert(
      favorites_.begin() +
          static_cast<ptrdiff_t>(std::min(index.value_or(favorites_.size()),
                                          favorites_.size())),
      std::move(favorite));
  // A tab is a favorite or a pinned site, not both.
  SetTabValue(tab, kPinnedKey, "");
  SetTabValue(tab, kFavoriteKey, id);
  SaveFavorites();
  NotifyChanged();
}

void SpacesController::AddFavoriteFromEntry(const std::string& entry_id,
                                            size_t index) {
  const spaces::PinnedEntry* entry =
      spaces::FindEntry(active_space().pinned, entry_id);
  if (!entry || entry->is_folder() || entry->url.empty()) {
    return;
  }
  favorites_.insert(
      favorites_.begin() +
          static_cast<ptrdiff_t>(std::min(index, favorites_.size())),
      spaces::MakeFavorite(entry->title, entry->url));
  SaveFavorites();
  NotifyChanged();
}

void SpacesController::MoveFavorite(const std::string& favorite_id,
                                    size_t index) {
  auto it = std::ranges::find(favorites_, favorite_id, &spaces::Favorite::id);
  if (it == favorites_.end()) {
    return;
  }
  spaces::Favorite favorite = std::move(*it);
  favorites_.erase(it);
  favorites_.insert(
      favorites_.begin() +
          static_cast<ptrdiff_t>(std::min(index, favorites_.size())),
      std::move(favorite));
  SaveFavorites();
  NotifyChanged();
}

void SpacesController::RemoveFavorite(const std::string& favorite_id) {
  // Its open tabs, if any, stay open as today tabs of the active Space.
  for (tabs::TabInterface* tab : TabsForFavorite(favorite_id)) {
    SetTabValue(tab, kFavoriteKey, "");
    SetTabValue(tab, kSpaceKey, active_space_id_);
  }
  favorite_shown_.erase(favorite_id);
  std::erase_if(favorites_, [&](const spaces::Favorite& f) {
    return f.id == favorite_id;
  });
  SaveFavorites();
  NotifyChanged();
}

void SpacesController::SetFavoriteSize(const std::string& favorite_id,
                                       spaces::TileSize size) {
  auto favorite = std::ranges::find(favorites_, favorite_id,
                                    &spaces::Favorite::id);
  if (favorite == favorites_.end() || favorite->size == size) {
    return;
  }
  favorite->size = size;
  SaveFavorites();
  NotifyChanged();
}

bool SpacesController::CanSplit(tabs::TabInterface* with,
                                tabs::TabInterface* tab) const {
  return with && tab && with != tab &&
         model_->GetIndexOfTab(with) != TabStripModel::kNoTab &&
         model_->GetIndexOfTab(tab) != TabStripModel::kNoTab &&
         !with->IsSplit() && !tab->IsSplit() && !IsFavoriteTab(with) &&
         !IsFavoriteTab(tab);
}

void SpacesController::SplitTabs(tabs::TabInterface* with,
                                 tabs::TabInterface* tab) {
  if (!CanSplit(with, tab)) {
    return;
  }
  // Both halves are shown together: they live in the same Space. A pinned
  // site of another Space does not follow its tab.
  if (SpaceOf(tab) != SpaceOf(with)) {
    SetTabValue(tab, kPinnedKey, "");
    SetTabValue(tab, kSpaceKey, SpaceOf(with));
  }
  // `with` is the pivot: `tab` moves next to it.
  model_->AddToNewSplit(
      {model_->GetIndexOfTab(with), model_->GetIndexOfTab(tab)},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kTabContextMenu);
  ActivateTab(tab);
}

std::vector<tabs::TabInterface*> SpacesController::SplitTabsOf(
    tabs::TabInterface* tab) const {
  if (!tab || !tab->GetSplit()) {
    return {};
  }
  if (SpacesController* owner = OwnerOf(tab); owner && owner != this) {
    return owner->SplitTabsOf(tab);
  }
  split_tabs::SplitTabData* split = model_->GetSplitData(*tab->GetSplit());
  return split ? split->ListTabs() : std::vector<tabs::TabInterface*>();
}

void SpacesController::Unsplit(tabs::TabInterface* member) {
  // A split of another window, listed in this one's sidebar too: its own
  // strip has it (here and below; Chromium crashes when asked for a split a
  // strip doesn't have).
  if (SpacesController* owner = OwnerOf(member); owner && owner != this) {
    owner->Unsplit(member);
    return;
  }
  if (member && member->GetSplit()) {
    model_->RemoveSplit(*member->GetSplit());
  }
}

void SpacesController::ReverseSplit(tabs::TabInterface* member) {
  if (SpacesController* owner = OwnerOf(member); owner && owner != this) {
    owner->ReverseSplit(member);
    return;
  }
  if (member && member->GetSplit()) {
    model_->ReverseTabsInSplit(*member->GetSplit());
  }
}

void SpacesController::ToggleSplitWithRecent() {
  tabs::TabInterface* active = ActiveTab();
  if (!active) {
    return;
  }
  if (active->IsSplit()) {
    Unsplit(active);
    return;
  }
  if (tabs::TabInterface* recent = RecentSplitPartner(active)) {
    SplitTabs(active, recent);
  }
}

tabs::TabInterface* SpacesController::RecentSplitPartner(
    tabs::TabInterface* active) const {
  const base::TimeTicks now = base::TimeTicks::Now();
  tabs::TabInterface* recent = nullptr;
  for (tabs::TabInterface* tab : VisibleTabs()) {
    if (CanSplit(active, tab) &&
        (!recent || IdleTime(tab, now) < IdleTime(recent, now))) {
      recent = tab;
    }
  }
  return recent;
}

bool SpacesController::CanOpenInSplit(tabs::TabInterface* tab) const {
  tabs::TabInterface* active = ActiveTab();
  if (!tab || !active) {
    return false;
  }
  return tab == active
             ? !active->IsSplit() && RecentSplitPartner(active) != nullptr
             : CanJoinSplit(tab);
}

void SpacesController::OpenInSplit(tabs::TabInterface* tab, bool below) {
  if (!CanOpenInSplit(tab)) {
    return;
  }
  tabs::TabInterface* active = ActiveTab();
  tabs::TabInterface* other = tab == active ? RecentSplitPartner(active) : tab;
  // Design: in a new column on the right, or under the first page of the
  // last column.
  tabs::TabInterface* anchor = active;
  if (std::vector<tabs::TabInterface*> pages = SplitTabsOf(active);
      !pages.empty()) {
    const SplitGrid grid = GridOf(
        *model_->GetSplitData(*active->GetSplit())->visual_data(),
        pages.size());
    anchor = below ? pages[pages.size() - grid.columns.back()] : pages.back();
  }
  JoinSplit(other, anchor, below ? SplitSide::kBottom : SplitSide::kRight);
}

bool SpacesController::CanJoinSplit(tabs::TabInterface* tab) const {
  tabs::TabInterface* active = ActiveTab();
  if (!active || !active->IsSplit()) {
    return CanSplit(active, tab);
  }
  return tab && !tab->IsSplit() && !IsFavoriteTab(tab) &&
         model_->GetIndexOfTab(tab) != TabStripModel::kNoTab &&
         SplitTabsOf(active).size() < kMaxSplitPages;
}

void SpacesController::JoinSplit(tabs::TabInterface* tab,
                                 tabs::TabInterface* anchor,
                                 SplitSide side) {
  if (CanJoinSplit(tab)) {
    InsertInSplit(tab, anchor, side);
  }
}

void SpacesController::InsertInSplit(tabs::TabInterface* tab,
                                     tabs::TabInterface* anchor,
                                     SplitSide side) {
  tabs::TabInterface* active = ActiveTab();
  std::vector<tabs::TabInterface*> pages = SplitTabsOf(active);
  split_tabs::SplitTabVisualData visual_data(
      split_tabs::SplitTabLayout::kSideBySide);
  if (pages.empty()) {
    pages = {active};
  } else {
    visual_data = *model_->GetSplitData(*active->GetSplit())->visual_data();
  }
  auto anchor_it = std::ranges::find(pages, anchor);
  if (anchor_it == pages.end()) {
    anchor_it = std::ranges::find(pages, active);
  }
  SplitGrid grid = GridOf(visual_data, pages.size());
  const size_t page = InsertPage(
      grid, static_cast<size_t>(anchor_it - pages.begin()), side);
  pages.insert(pages.begin() + page, tab);
  StoreGrid(grid, visual_data);
  // The pages are shown together: they live in the same Space. A pinned
  // site of another Space does not follow its tab.
  if (SpaceOf(tab) != SpaceOf(active)) {
    SetTabValue(tab, kPinnedKey, "");
    SetTabValue(tab, kSpaceKey, SpaceOf(active));
  }
  if (active->GetSplit()) {
    model_->RemoveSplit(*active->GetSplit());
  }
  SplitInOrder(pages, visual_data, active);
  ActivateTab(tab);
}

void SpacesController::RemoveFromSplit(tabs::TabInterface* member) {
  if (SpacesController* owner = OwnerOf(member); owner && owner != this) {
    owner->RemoveFromSplit(member);
    return;
  }
  std::vector<tabs::TabInterface*> pages = SplitTabsOf(member);
  const auto it = std::ranges::find(pages, member);
  if (it == pages.end()) {
    return;
  }
  const size_t page = static_cast<size_t>(it - pages.begin());
  if (pages.size() == 2) {
    tabs::TabInterface* other = pages[1 - page];
    Unsplit(member);
    ActivateTab(other);
    return;
  }
  split_tabs::SplitTabVisualData visual_data =
      *model_->GetSplitData(*member->GetSplit())->visual_data();
  SplitGrid grid = GridOf(visual_data, pages.size());
  RemovePage(grid, page);
  StoreGrid(grid, visual_data);
  pages.erase(it);
  if (member == ActiveTab()) {
    ActivateTab(pages[std::min(page, pages.size() - 1)]);
  }
  model_->RemoveSplit(*member->GetSplit());
  // The page leaves for just after the split.
  int last = TabStripModel::kNoTab;
  for (tabs::TabInterface* other : pages) {
    last = std::max(last, model_->GetIndexOfTab(other));
  }
  if (const int index = model_->GetIndexOfTab(member); index < last) {
    model_->MoveWebContentsAt(index, last, /*select_after_move=*/false);
  }
  SplitInOrder(pages, visual_data, pages[0]);
}

void SpacesController::SplitInOrder(
    const std::vector<tabs::TabInterface*>& pages,
    const split_tabs::SplitTabVisualData& visual_data,
    tabs::TabInterface* stay) {
  if (pages.size() < 2) {
    return;
  }
  auto stay_it = std::ranges::find(pages, stay);
  const size_t k =
      stay_it == pages.end() ? 0 : static_cast<size_t>(stay_it - pages.begin());
  // Final indices, once the moved tab is taken out of the strip.
  for (size_t i = k + 1; i < pages.size(); ++i) {
    const int previous = model_->GetIndexOfTab(pages[i - 1]);
    const int index = model_->GetIndexOfTab(pages[i]);
    const int to = index < previous ? previous : previous + 1;
    if (index != to) {
      model_->MoveWebContentsAt(index, to, /*select_after_move=*/false);
    }
  }
  for (size_t i = k; i-- > 0;) {
    const int next = model_->GetIndexOfTab(pages[i + 1]);
    const int index = model_->GetIndexOfTab(pages[i]);
    const int to = index < next ? next - 1 : next;
    if (index != to) {
      model_->MoveWebContentsAt(index, to, /*select_after_move=*/false);
    }
  }
  const int first = model_->GetIndexOfTab(pages[0]);
  std::vector<int> indices;
  for (size_t i = 0; i < pages.size(); ++i) {
    indices.push_back(first + static_cast<int>(i));
  }
  model_->AddToNewSplit(indices, visual_data,
                        split_tabs::SplitTabCreatedSource::kTabContextMenu);
}

void SpacesController::SaveSplitGrid(
    const std::vector<tabs::TabInterface*>& pages,
    const split_tabs::SplitTabVisualData& visual_data) {
  if (pages.size() < 3 || PageCount(visual_data.bro_grid()) != pages.size()) {
    return;
  }
  const std::string text = SerializeGrid(visual_data.bro_grid());
  for (tabs::TabInterface* page : pages) {
    SetTabValue(page, spaces::kSplitGridKey, text);
  }
}

void SpacesController::RestoreSplitGrid(split_tabs::SplitTabId split_id,
                                        SplitGrid grid) {
  if (!model_->ContainsSplit(split_id) ||
      model_->GetSplitData(split_id)->ListTabs().size() != PageCount(grid)) {
    return;
  }
  split_tabs::SplitTabVisualData visual_data =
      *model_->GetSplitData(split_id)->visual_data();
  StoreGrid(grid, visual_data);
  model_->BroUpdateSplitVisualData(split_id, visual_data);
}

void SpacesController::ResplitRemaining(
    std::vector<tabs::TabHandle> pages,
    split_tabs::SplitTabVisualData visual_data) {
  SplitGrid grid = GridOf(visual_data, pages.size());
  std::vector<tabs::TabInterface*> remaining;
  for (size_t i = pages.size(); i-- > 0;) {
    tabs::TabInterface* tab = pages[i].Get();
    if (!tab || model_->GetIndexOfTab(tab) == TabStripModel::kNoTab) {
      RemovePage(grid, i);
      continue;
    }
    if (tab->IsSplit()) {
      // Already in a split again.
      return;
    }
    remaining.insert(remaining.begin(), tab);
  }
  // Ended on purpose (all its pages are still here), or too few left.
  if (remaining.size() == pages.size() || remaining.size() < 2) {
    return;
  }
  StoreGrid(grid, visual_data);
  SplitInOrder(remaining, visual_data, remaining[0]);
}

std::vector<tabs::TabInterface*> SpacesController::ShownTabs() const {
  tabs::TabInterface* active = ActiveTab();
  if (!active) {
    return {};
  }
  std::vector<tabs::TabInterface*> shown = SplitTabsOf(active);
  return shown.empty() ? std::vector{active} : shown;
}

bool SpacesController::ShowsFullscreen() {
  if (browser_->GetWindow() && browser_->GetWindow()->IsFullscreen()) {
    return true;
  }
  for (tabs::TabInterface* tab : ShownTabs()) {
    if (tab->GetContents()->IsFullscreen()) {
      return true;
    }
  }
  return false;
}

void SpacesController::WindowLeft(bool force) {
  if (!force) {
    if (browser_->IsActive()) {
      return;
    }
    // Bro's popups over the window (menus, command bar) keep it in use.
    views::Widget* widget =
        browser_->GetWindow()
            ? views::Widget::GetWidgetForNativeWindow(
                  browser_->GetWindow()->GetNativeWindow())
            : nullptr;
    if (widget) {
      for (views::Widget* child :
           views::Widget::GetAllChildWidgets(widget->GetNativeView())) {
        if (child != widget && child->IsActive()) {
          return;
        }
      }
    }
    // A video full screen stays where the user put it.
    if (ShowsFullscreen()) {
      return;
    }
    // Still in sight (the user works on another screen): the video plays
    // on, until the window is covered or minimized.
    const std::vector<tabs::TabInterface*> shown = ShownTabs();
    if (!shown.empty() && std::ranges::all_of(shown, [](tabs::TabInterface* t) {
          return t->GetContents()->GetVisibility() ==
                 content::Visibility::VISIBLE;
        })) {
      sight_watch_ =
          std::make_unique<SightWatch>(this, shown.front()->GetContents());
      return;
    }
  }
  sight_watch_.reset();
  std::vector<std::pair<content::WebContents*, bool>> shown;
  for (tabs::TabInterface* tab : ShownTabs()) {
    shown.emplace_back(tab->GetContents(), StateOf(tab).audible);
  }
  OnWindowLeft(shown);
}

void SpacesController::WindowOutOfSight() {
  if (!sight_watch_) {
    return;
  }
  sight_watch_.reset();
  if (browser_->IsActive() || ShowsFullscreen()) {
    return;
  }
  std::vector<std::pair<content::WebContents*, bool>> shown;
  for (tabs::TabInterface* tab : ShownTabs()) {
    shown.emplace_back(tab->GetContents(), StateOf(tab).audible);
  }
  OnWindowLeft(shown);
}

void SpacesController::WindowReturned() {
  sight_watch_.reset();
  // What the iPhone changed meanwhile.
  if (sync::BroSyncService* sync = sync::BroSyncService::ForProfile(profile())) {
    sync->SyncSoon();
  }
  std::vector<content::WebContents*> shown;
  for (tabs::TabInterface* tab : ShownTabs()) {
    shown.push_back(tab->GetContents());
  }
  OnWindowReturned(shown);
}

bool SpacesController::CanSleep(tabs::TabInterface* tab) const {
  return tab && !IsShown(tab) && !StateOf(tab).sleeping;
}

void SpacesController::SleepTab(tabs::TabInterface* tab) {
  if (!CanSleep(tab)) {
    return;
  }
  if (auto* lifecycle =
          resource_coordinator::TabLifecycleUnitExternal::FromWebContents(
              tab->GetContents())) {
    lifecycle->DiscardTab(::mojom::LifecycleUnitDiscardReason::EXTERNAL);
  }
}

bool SpacesController::IsSplitStacked(tabs::TabInterface* member) const {
  if (SpacesController* owner = OwnerOf(member); owner && owner != this) {
    return owner->IsSplitStacked(member);
  }
  split_tabs::SplitTabData* split =
      member && member->GetSplit() ? model_->GetSplitData(*member->GetSplit())
                                   : nullptr;
  return split && split->visual_data()->split_layout() ==
                      split_tabs::SplitTabLayout::kStacked;
}

SplitGrid SpacesController::SplitGridOf(tabs::TabInterface* member) const {
  if (SpacesController* owner = OwnerOf(member); owner && owner != this) {
    return owner->SplitGridOf(member);
  }
  const std::vector<tabs::TabInterface*> pages = SplitTabsOf(member);
  if (pages.empty()) {
    return SplitGrid();
  }
  return GridOf(*model_->GetSplitData(*member->GetSplit())->visual_data(),
                pages.size());
}

void SpacesController::ToggleSplitLayout(tabs::TabInterface* member) {
  if (SpacesController* owner = OwnerOf(member); owner && owner != this) {
    owner->ToggleSplitLayout(member);
    return;
  }
  if (!member || !member->GetSplit()) {
    return;
  }
  model_->UpdateSplitLayout(*member->GetSplit(),
                            IsSplitStacked(member)
                                ? split_tabs::SplitTabLayout::kSideBySide
                                : split_tabs::SplitTabLayout::kStacked);
}

// static
std::vector<display::Display> SpacesController::Screens() {
  std::vector<display::Display> screens =
      display::Screen::Get()->GetAllDisplays();
  std::ranges::sort(screens, [](const display::Display& a,
                                const display::Display& b) {
    return std::pair(a.bounds().x(), a.bounds().y()) <
           std::pair(b.bounds().x(), b.bounds().y());
  });
  return screens;
}

size_t SpacesController::CurrentScreen() const {
  const display::Display current =
      display::Screen::Get()->GetDisplayMatching(
          browser_->GetWindow()->GetBounds());
  const std::vector<display::Display> screens = Screens();
  auto it = std::ranges::find(screens, current.id(), &display::Display::id);
  return it == screens.end() ? 0 : it - screens.begin();
}

bool SpacesController::CanMoveToNewWindow(tabs::TabInterface* tab) const {
  if (!tab || model_->GetIndexOfTab(tab) == TabStripModel::kNoTab) {
    return false;
  }
  const size_t moving = tab->IsSplit() ? SplitTabsOf(tab).size() : 1;
  return static_cast<size_t>(model_->count()) > moving;
}

bool SpacesController::CanMoveToWindow(tabs::TabInterface* tab) const {
  return tab && model_->GetIndexOfTab(tab) != TabStripModel::kNoTab;
}

BrowserWindowInterface* SpacesController::MoveToNewWindow(
    tabs::TabInterface* tab) {
  if (!CanMoveToNewWindow(tab)) {
    return nullptr;
  }
  std::vector<int> indices;
  for (tabs::TabInterface* t :
       tab->IsSplit() ? SplitTabsOf(tab) : std::vector{tab}) {
    indices.push_back(model_->GetIndexOfTab(t));
  }
  std::ranges::sort(indices);
  // The tab keeps its Bro data (Space, pinned site): the new window opens on
  // its Space.
  chrome::MoveTabsToNewWindow(browser_, indices);
  return tab->GetBrowserWindowInterface();
}

void SpacesController::MoveToNewWindowAt(tabs::TabInterface* tab,
                                         const gfx::Point& point) {
  if (!tab) {
    return;
  }
  const gfx::Rect current = browser_->GetWindow()->GetBounds();
  BrowserWindowInterface* window =
      CanMoveToNewWindow(tab) ? MoveToNewWindow(tab) : browser_.get();
  if (!window || !window->GetWindow()) {
    return;
  }
  // The window's size, its top left a little up and left of the pointer, on
  // the screen under it.
  gfx::Rect bounds(point - gfx::Vector2d(current.width() / 4, 20),
                   current.size());
  bounds.AdjustToFit(
      display::Screen::Get()->GetDisplayNearestPoint(point).work_area());
  window->GetWindow()->SetBounds(bounds);
  window->GetWindow()->Activate();
}

BrowserWindowInterface* SpacesController::OtherWindowAt(
    const gfx::Point& point) const {
  // The last activated windows are on top (macOS raises the window it
  // activates): the first one found under the point is the one seen there.
  BrowserWindowInterface* found = nullptr;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* window) {
        if (window != browser_ && window->GetProfile() == browser_->GetProfile() &&
            FromWindow(window) && window->GetWindow() &&
            window->GetWindow()->IsVisible() &&
            !window->GetWindow()->IsMinimized() &&
            window->GetWindow()->GetBounds().Contains(point)) {
          found = window;
          return false;
        }
        return true;
      });
  return found;
}

void SpacesController::MoveToWindow(tabs::TabInterface* tab,
                                    BrowserWindowInterface* target) {
  SpacesController* other = target ? FromWindow(target) : nullptr;
  if (!other || other == this || !CanMoveToWindow(tab)) {
    return;
  }
  std::vector<tabs::TabInterface*> moving =
      tab->IsSplit() ? SplitTabsOf(tab) : std::vector{tab};
  // The tab joins what the other window shows: its Space (a pinned site of
  // another Space does not follow).
  const std::string space = other->active_space().id;
  std::vector<int> indices;
  for (tabs::TabInterface* t : moving) {
    if (IsFavoriteTab(t)) {
      // A favorite's tab: of the favorite, wherever it is.
    } else if (SpaceOf(t) != space) {
      SetTabValue(t, kPinnedKey, "");
      SetTabValue(t, kSpaceKey, space);
    } else if (const std::string entry =
                   spaces::GetTabValue(t->GetHandle(), kPinnedKey)
                       .value_or("");
               !entry.empty() && other->TabForEntry(entry)) {
      // That window has its own tab for this pinned site: this one becomes
      // one of today's tabs there.
      SetTabValue(t, kPinnedKey, "");
    }
    indices.push_back(model_->GetIndexOfTab(t));
  }
  std::ranges::sort(indices);
  tabs::TabInterface* shown = other->ActiveTab();
  const bool today = IsTodayTab(tab);
  chrome::MoveTabsToExistingWindow(browser_, target, indices);
  // Chromium adds it at the end. One of today's tabs keeps its place in
  // the list (every window's): there, in that window's strip; another, next
  // to the page the window shows.
  if (today) {
    other->ArrangeStrip();
  } else if (shown && shown != tab && other->OwnerOf(shown) == other) {
    other->MoveInStrip(tab, shown, /*after=*/true);
  }
  NotifyChanged();
  other->ActivateTab(tab);
  target->GetWindow()->Activate();
}

void SpacesController::SendToScreen(tabs::TabInterface* tab, size_t screen) {
  const std::vector<display::Display> screens = Screens();
  if (screen < screens.size()) {
    ShowOnDisplay(tab, screens[screen]);
  }
}

void SpacesController::SendToScreenFullscreen(tabs::TabInterface* tab,
                                              size_t screen) {
  const std::vector<display::Display> screens = Screens();
  if (screen < screens.size()) {
    FullscreenOnDisplay(tab, screens[screen]);
  }
}

void SpacesController::FullscreenOnDisplay(tabs::TabInterface* tab,
                                           const display::Display& display) {
  if (!tab) {
    return;
  }
  BrowserWindowInterface* window =
      CanMoveToNewWindow(tab) ? MoveToNewWindow(tab) : browser_.get();
  if (!window || !window->GetWindow()) {
    return;
  }
  auto* fullscreen =
      ExclusiveAccessManager::From(window)->fullscreen_controller();
  if (fullscreen->IsFullscreenForBrowser()) {
    // Already full screen (the page was all this window showed): it leaves
    // full screen first, then moves.
    fullscreen->ToggleBrowserFullscreenMode(/*user_initiated=*/true);
  }
  window->GetWindow()->SetBounds(display.work_area());
  window->GetWindow()->Activate();
  // Once the window stands on that screen (macOS goes full screen on the
  // window's display).
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> window) {
            if (window && !ExclusiveAccessManager::From(window.get())
                               ->fullscreen_controller()
                               ->IsFullscreenForBrowser()) {
              chrome::ToggleFullscreenMode(window.get(),
                                           /*user_initiated=*/true);
            }
            if (window) {
              VLOG(1) << "Bro full screen on "
                      << window->GetWindow()->GetBounds().ToString() << ": "
                      << ExclusiveAccessManager::From(window.get())
                             ->fullscreen_controller()
                             ->IsFullscreenForBrowser();
            }
          },
          window->GetWeakPtr()),
      base::Milliseconds(400));
}

void SpacesController::ShowOnDisplay(tabs::TabInterface* tab,
                                     const display::Display& display) {
  if (!tab) {
    return;
  }
  BrowserWindowInterface* window =
      CanMoveToNewWindow(tab) ? MoveToNewWindow(tab) : browser_.get();
  if (window && window->GetWindow()) {
    window->GetWindow()->SetBounds(display.work_area());
    window->GetWindow()->Activate();
  }
}

std::u16string SpacesController::TitleOf(tabs::TabInterface* tab) const {
  const std::string name =
      spaces::GetTabValue(tab->GetHandle(), spaces::kTitleKey).value_or("");
  // Chromium's title has fallbacks (the address while loading).
  return name.empty() ? TabUIHelper::From(tab)->GetTitle()
                      : base::UTF8ToUTF16(name);
}

void SpacesController::RenameTab(tabs::TabInterface* tab,
                                 const std::u16string& title) {
  const std::u16string trimmed(
      base::TrimWhitespace(title, base::TRIM_ALL));
  SetTabValue(tab, spaces::kTitleKey,
              trimmed == TabUIHelper::From(tab)->GetTitle()
                  ? std::string()
                  : base::UTF16ToUTF8(trimmed));
  NotifyChanged();
}

bool SpacesController::IsActiveTab(const tabs::TabInterface* tab) const {
  return model_->GetActiveTab() == tab;
}

tabs::TabInterface* SpacesController::ActiveTab() const {
  return model_->GetActiveTab();
}

SpacesController::TabState SpacesController::StateOf(
    tabs::TabInterface* tab) const {
  if (SpacesController* owner = OwnerOf(tab); owner && owner != this) {
    return owner->StateOf(tab);
  }
  TabState state;
  content::WebContents* contents = tab->GetContents();
  if (auto* lifecycle =
          resource_coordinator::TabLifecycleUnitExternal::FromWebContents(
              contents)) {
    const auto lifecycle_state = lifecycle->GetTabState();
    state.frozen = lifecycle_state ==
                   ::mojom::LifecycleUnitState::FROZEN;
    state.sleeping = lifecycle_state ==
                     ::mojom::LifecycleUnitState::DISCARDED;
  }
  state.sleeping |= contents->WasDiscarded();
  state.loading = contents->IsLoading();
  if (const tabs::TabAlertController* alerts =
          tabs::TabAlertController::From(tab)) {
    state.audible = std::ranges::contains(alerts->GetAllActiveAlerts(),
                                          tabs::TabAlert::kAudioPlaying);
  }
  if (const auto* page = webkit::WebKitPage::FromWebContents(contents)) {
    state.audible |= page->IsPlaying();
  }
  state.muted = contents->IsAudioMuted();
  state.news = news_tabs_.contains(tab->GetHandle());
  return state;
}

bool SpacesController::UpdateNews(tabs::TabInterface* tab) {
  // How long after a page's load its count is its own, not news: Gmail
  // writes it a few seconds after loading.
  constexpr base::TimeDelta kSettle = base::Seconds(15);
  content::WebContents* contents = tab->GetContents();
  const tabs::TabHandle handle = tab->GetHandle();
  const int count = spaces::NotificationCount(contents->GetTitle());
  const content::NavigationEntry* entry =
      contents->GetController().GetLastCommittedEntry();
  const bool settling =
      contents->IsLoading() || !entry ||
      base::Time::Now() - entry->GetTimestamp() < kSettle;
  auto seen = seen_counts_.find(handle);
  if (seen == seen_counts_.end() || IsShown(tab) || settling ||
      count < seen->second) {
    // Seen, loading, or read elsewhere (the count went down).
    seen_counts_[handle] = count;
  }
  bool news = count > seen_counts_[handle];
  // Development aid (captures): --bro-news-test=HOST,HOST… gives the tabs
  // of those sites news while they are not shown.
  if (const std::string hosts =
          base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
              "bro-news-test");
      !hosts.empty()) {
    const GURL url = contents->GetLastCommittedURL();
    for (const std::string& host : base::SplitString(
             hosts, ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
      if (url.DomainIs(host)) {
        news = !IsShown(tab);
      }
    }
  }
  if (news == news_tabs_.contains(handle)) {
    return false;
  }
  if (news) {
    news_tabs_.insert(handle);
  } else {
    news_tabs_.erase(handle);
  }
  return true;
}

void SpacesController::ActivateSpace(const std::string& space_id) {
  if (!HasSpace(space_id) || space_id == active_space_id_) {
    return;
  }
  SetActiveSpace(space_id);
  if (tabs::TabInterface* tab = LastActiveTabOf(space_id)) {
    ActivateTab(tab);
  } else {
    // An empty Space shows its empty page, not a new tab.
    ShowSpaceHome();
  }
}

void SpacesController::AddSpace() {
  spaces::Space space = spaces::MakeNewSpace(spaces_);
  space.profile = active_space().profile;
  const std::string id = space.id;
  spaces_.push_back(std::move(space));
  SaveSpaces();
  ActivateSpace(id);
}

void SpacesController::RenameSpace(const std::string& space_id,
                                   const std::string& name) {
  auto space = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  if (space == spaces_.end() || name.empty() || space->name == name) {
    return;
  }
  space->name = name;
  SaveSpaces();
}

void SpacesController::MoveSpace(const std::string& space_id, size_t index) {
  auto space = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  if (space == spaces_.end()) {
    return;
  }
  const size_t from = space - spaces_.begin();
  index = std::min(index, spaces_.size() - 1);
  if (from == index) {
    return;
  }
  spaces::Space moved = std::move(*space);
  spaces_.erase(space);
  spaces_.insert(spaces_.begin() + index, std::move(moved));
  SaveSpaces();
}

void SpacesController::SetSpaceHue(const std::string& space_id, int hue) {
  auto space = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  if (space == spaces_.end() || space->hue == hue) {
    return;
  }
  space->hue = hue;
  SaveSpaces();
}

void SpacesController::SetSpaceTint(const std::string& space_id,
                                    const spaces::SpaceTint& tint) {
  auto space = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  if (space == spaces_.end() ||
      (space->hue == tint.hue && space->theme == tint.theme())) {
    return;
  }
  space->hue = tint.hue;
  space->intensity = tint.intensity();
  space->theme = tint.theme();
  SaveSpaces();
}

void SpacesController::PreviewTint(
    std::optional<spaces::SpaceTint> preview) {
  if (!preview && !tint_preview_) {
    return;
  }
  tint_preview_ = preview;
  NotifyChanged();
}

void SpacesController::SetSpaceIcon(const std::string& space_id,
                                    const std::string& icon) {
  auto space = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  const std::string value = icon == "dot" ? std::string() : icon;
  if (space == spaces_.end() || space->icon == value) {
    return;
  }
  space->icon = value;
  SaveSpaces();
}

const spaces::Space* SpacesController::NeighborOf(
    const std::string& space_id) const {
  auto space = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  if (space == spaces_.end() || spaces_.size() < 2) {
    return nullptr;
  }
  return std::next(space) != spaces_.end() ? &*std::next(space)
                                           : &*std::prev(space);
}

void SpacesController::DeleteSpace(const std::string& space_id) {
  const spaces::Space* neighbor = NeighborOf(space_id);
  if (!neighbor) {
    return;
  }
  const std::string fallback = neighbor->id;
  // Its own favorites go; their tabs go with its other tabs.
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (const spaces::Favorite* favorite = FavoriteOf(tab);
        favorite && favorite->space_id == space_id) {
      SetTabValue(tab, kFavoriteKey, "");
    }
  }
  if (std::erase_if(all_favorites_, [&](const spaces::Favorite& f) {
        return f.space_id == space_id;
      })) {
    spaces::SaveFavorites(profile()->GetPrefs(), all_favorites_);
  }
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (!IsFavoriteTab(tab) && SpaceOf(tab) == space_id) {
      SetTabValue(tab, kSpaceKey, fallback);
    }
  }
  std::erase_if(spaces_,
                [&](const spaces::Space& s) { return s.id == space_id; });
  const bool was_active = active_space_id_ == space_id;
  SaveSpaces();
  if (was_active) {
    active_space_id_.clear();
    ActivateSpace(fallback);
  }
}

void SpacesController::ActivateTab(tabs::TabInterface* tab) {
  if (SpacesController* owner = OwnerOf(tab); owner && owner != this) {
    BringHere(tab);
    return;
  }
  const int index = model_->GetIndexOfTab(tab);
  if (index != TabStripModel::kNoTab) {
    model_->ActivateTabAt(index, TabStripUserGestureDetails(
                                     TabStripUserGestureDetails::GestureType::
                                         kOther));
  }
}

void SpacesController::CloseTab(tabs::TabInterface* tab) {
  if (SpacesController* owner = OwnerOf(tab); owner && owner != this) {
    owner->CloseTab(tab);
    return;
  }
  const int index = model_->GetIndexOfTab(tab);
  if (index != TabStripModel::kNoTab) {
    model_->CloseWebContentsAt(index,
                               TabCloseTypes::CLOSE_USER_GESTURE |
                                   TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  }
}

tabs::TabInterface* SpacesController::OpenTab(const GURL& url,
                                             bool foreground) {
  content::WebContents* contents = chrome::AddAndReturnTabAt(
      browser_, url, /*index=*/-1, foreground);
  return contents ? tabs::TabInterface::MaybeGetFromContents(contents)
                  : nullptr;
}

void SpacesController::OpenSearchHome() {
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(browser_->GetProfile());
  const TemplateURL* engine = SearchEngine();
  GURL home;
  if (service && engine) {
    // Its search URL, without terms, down to its site.
    home = GURL(engine->url_ref().ReplaceSearchTerms(
                    TemplateURLRef::SearchTermsArgs(std::u16string()),
                    service->search_terms_data()))
               .GetWithEmptyPath();
  }
  if (!home.is_valid() || !home.SchemeIsHTTPOrHTTPS()) {
    NewTab();
    return;
  }
  OpenInNewTab(home);
}

void SpacesController::SetMuted(tabs::TabInterface* tab, bool muted) {
  SetTabAudioMuted(tab->GetContents(), muted, TabMutedReason::kAudioIndicator,
                   std::string());
}

void SpacesController::DuplicateTab(tabs::TabInterface* tab) {
  const int index = model_->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab ||
      !chrome::CanDuplicateTabAt(browser_, index)) {
    return;
  }
  const std::string space = SpaceOf(tab);
  const std::string entry_id =
      spaces::GetTabValue(tab->GetHandle(), kPinnedKey).value_or("");
  content::WebContents* copy = chrome::DuplicateTabAt(browser_, index);
  tabs::TabInterface* added =
      copy ? tabs::TabInterface::MaybeGetFromContents(copy) : nullptr;
  if (!added) {
    return;
  }
  SetTabValue(added, kSpaceKey, space);
  const spaces::PinnedEntry* entry =
      space == active_space_id_
          ? spaces::FindEntry(active_space().pinned, entry_id)
          : nullptr;
  if (!entry) {
    // One of today's tabs: its copy right below it.
    MoveTabNextTo(added, tab, /*after=*/true);
    return;
  }
  // A pinned site: its copy is one too, right below it (in its folder).
  spaces::PinnedEntry pinned =
      spaces::PinnedEntry::Site(entry->title, entry->url);
  pinned.renamed = entry->renamed;
  const std::string id = pinned.id;
  spaces::InsertEntry(mutable_active_space().pinned, std::move(pinned),
                      entry_id, /*after=*/true);
  SetTabValue(added, kPinnedKey, id);
  SaveSpaces();
}

void SpacesController::NewTab() {
  // Not IDC_NEW_TAB: in Bro windows that command opens the command bar.
  chrome::NewTab(browser_, NewTabTypes::kNewTabButton);
}

bool SpacesController::IsHomeTab(const tabs::TabInterface* tab) const {
  return spaces::GetTabValue(tab->GetHandle(), kHomeKey) == "1";
}

void SpacesController::ShowSpaceHome() {
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (IsHomeTab(tab) && SpaceOf(tab) == active_space_id_) {
      ActivateTab(tab);
      return;
    }
  }
  content::WebContents* contents = chrome::AddAndReturnTabAt(
      browser_, GURL(chrome::kChromeUINewTabURL), /*index=*/-1,
      /*foreground=*/true);
  if (tabs::TabInterface* home =
          contents ? tabs::TabInterface::MaybeGetFromContents(contents)
                   : nullptr) {
    SetTabValue(home, kSpaceKey, active_space_id_);
    SetTabValue(home, kHomeKey, "1");
  }
  NotifyChanged();
}

void SpacesController::SleepBackgroundTabs() {
  PutIdleTabsToSleep(/*force=*/true);
}

std::vector<std::pair<tabs::TabInterface*, const spaces::Space*>>
SpacesController::AllTabs() const {
  std::vector<std::pair<tabs::TabInterface*, const spaces::Space*>> tabs;
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (IsFavoriteTab(tab) || IsHomeTab(tab)) {
      continue;
    }
    const std::string space_id = SpaceOf(tab);
    for (const spaces::Space& space : spaces_) {
      if (space.id == space_id) {
        tabs.emplace_back(tab, &space);
      }
    }
  }
  std::ranges::sort(tabs, [](const auto& a, const auto& b) {
    return a.first->GetContents()->GetLastActiveTimeTicks() >
           b.first->GetContents()->GetLastActiveTimeTicks();
  });
  return tabs;
}

void SpacesController::CleanToday() {
  std::vector<tabs::TabHandle> today;
  for (tabs::TabInterface* tab : TodayTabs()) {
    today.push_back(tab->GetHandle());
  }
  if (today.empty()) {
    return;
  }
  // Closing a window's last tab closes the window, and another Space would
  // show: the Space's empty page when nothing of it stays.
  if (VisibleTabs().size() == today.size()) {
    ShowSpaceHome();
  }
  for (tabs::TabHandle handle : today) {
    if (tabs::TabInterface* tab = handle.Get()) {
      CloseTab(tab);
    }
  }
}

void SpacesController::OpenEntry(std::string entry_id) {
  if (tabs::TabInterface* tab = SharedTabForEntry(entry_id)) {
    ActivateTab(tab);
    return;
  }
  const spaces::PinnedEntry* entry =
      spaces::FindEntry(active_space().pinned, entry_id);
  if (!entry || entry->is_folder()) {
    return;
  }
  content::WebContents* contents = chrome::AddSelectedTabWithURL(
      browser_, GURL(entry->url), ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  if (tabs::TabInterface* tab =
          contents ? tabs::TabInterface::MaybeGetFromContents(contents)
                   : nullptr) {
    SetTabValue(tab, kPinnedKey, entry_id);
  }
}

void SpacesController::PinTab(tabs::TabInterface* tab,
                              const std::string& folder_id) {
  PinTabAt(tab, folder_id, /*anchor_id=*/"", /*after=*/false);
}

void SpacesController::PinTabNextTo(tabs::TabInterface* tab,
                                    const std::string& anchor_id,
                                    bool after) {
  PinTabAt(tab, /*folder_id=*/"", anchor_id, after);
}

void SpacesController::PinTabAt(tabs::TabInterface* tab,
                                const std::string& folder_id,
                                const std::string& anchor_id,
                                bool after) {
  content::WebContents* contents = tab->GetContents();
  const GURL url = contents->GetLastCommittedURL();
  if (!url.is_valid() || url.is_empty() || IsFavoriteTab(tab)) {
    return;
  }
  // Pinned: out of its today group.
  SetTabValue(tab, spaces::kTopicKey, "");
  spaces::PinnedTree& tree = mutable_active_space().pinned;
  // A tab already linked to a pinned site moves that site instead.
  const std::string current =
      spaces::GetTabValue(tab->GetHandle(), kPinnedKey).value_or("");
  if (spaces::FindEntry(tree, current)) {
    if (anchor_id.empty()) {
      MoveEntry(current, folder_id);
    } else {
      MoveEntryNextTo(current, anchor_id, after);
    }
    return;
  }
  spaces::PinnedEntry entry = spaces::PinnedEntry::Site(
      base::UTF16ToUTF8(TitleOf(tab)), url.spec());
  // A tab the user named keeps its name once pinned.
  entry.renamed =
      !spaces::GetTabValue(tab->GetHandle(), spaces::kTitleKey)
           .value_or("")
           .empty();
  const std::string id = entry.id;
  if (anchor_id.empty()) {
    spaces::AddEntry(tree, std::move(entry), folder_id);
  } else {
    spaces::InsertEntry(tree, std::move(entry), anchor_id, after);
  }
  SetTabValue(tab, kPinnedKey, id);
  SaveSpaces();
}

void SpacesController::PinActiveTab() {
  if (tabs::TabInterface* tab = model_->GetActiveTab();
      tab && !spaces::FindEntry(active_space().pinned,
                                spaces::GetTabValue(tab->GetHandle(),
                                                    kPinnedKey)
                                    .value_or(""))) {
    PinTab(tab, "");
  }
}

void SpacesController::Unpin(std::string entry_id) {
  // Its open tab, if any, stays open as a today tab.
  if (tabs::TabInterface* tab = TabForEntry(entry_id)) {
    SetTabValue(tab, kPinnedKey, "");
  }
  spaces::TakeEntry(mutable_active_space().pinned, entry_id);
  SaveSpaces();
}

bool SpacesController::CanMoveToSpace(tabs::TabInterface* tab,
                                      const std::string& entry_id,
                                      const std::string& space_id) const {
  // Favorites belong to every Space.
  return HasSpace(space_id) && space_id != active_space_id_ &&
         (tab ? !IsFavoriteTab(tab) : !entry_id.empty());
}

void SpacesController::MoveToSpace(tabs::TabInterface* tab,
                                   const std::string& entry_id,
                                   const std::string& space_id) {
  if (!CanMoveToSpace(tab, entry_id, space_id)) {
    return;
  }
  // Today's groups stay in their Space.
  if (tab) {
    SetTabValue(tab, spaces::kTopicKey, "");
  }
  auto target = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  if (!entry_id.empty()) {
    if (std::optional<spaces::PinnedEntry> entry =
            spaces::TakeEntry(mutable_active_space().pinned, entry_id)) {
      spaces::AddEntry(target->pinned, std::move(*entry), std::string());
    }
  }
  bool shown = false;
  if (tab) {
    for (tabs::TabInterface* t :
         tab->IsSplit() ? SplitTabsOf(tab) : std::vector{tab}) {
      shown |= IsShown(t);
      SetTabValue(t, kSpaceKey, space_id);
    }
  }
  SaveSpaces();
  if (shown) {
    SetActiveSpace(space_id);
    ActivateTab(tab);
  } else {
    NotifyChanged();
  }
}

void SpacesController::MoveEntry(const std::string& entry_id,
                                 const std::string& folder_id) {
  spaces::PinnedTree& tree = mutable_active_space().pinned;
  if (std::optional<spaces::PinnedEntry> entry =
          spaces::TakeEntry(tree, entry_id)) {
    spaces::AddEntry(tree, std::move(*entry), folder_id);
    SaveSpaces();
  }
}

void SpacesController::MoveEntryNextTo(const std::string& entry_id,
                                       const std::string& anchor_id,
                                       bool after) {
  spaces::PinnedTree& tree = mutable_active_space().pinned;
  if (entry_id == anchor_id || !spaces::FindEntry(tree, anchor_id)) {
    return;
  }
  if (std::optional<spaces::PinnedEntry> entry =
          spaces::TakeEntry(tree, entry_id)) {
    spaces::InsertEntry(tree, std::move(*entry), anchor_id, after);
    SaveSpaces();
  }
}

void SpacesController::MoveTabNextTo(tabs::TabInterface* tab,
                                     tabs::TabInterface* anchor,
                                     bool after) {
  if (!tab || !anchor || tab == anchor ||
      (tab->GetSplit() && tab->GetSplit() == anchor->GetSplit())) {
    return;
  }
  PlaceNextTo(tab, anchor, after);
  // A tab of another window dragged here comes here, at that place.
  if (OwnerOf(tab) != this) {
    BringHere(tab);
    return;
  }
  ArrangeStrips();
}

void SpacesController::MoveInStrip(tabs::TabInterface* tab,
                                   tabs::TabInterface* anchor,
                                   bool after) {
  if (!tab || !anchor || tab == anchor ||
      (tab->GetSplit() && tab->GetSplit() == anchor->GetSplit()) ||
      OwnerOf(tab) != this || OwnerOf(anchor) != this) {
    return;
  }
  // Index ranges, a split being one block.
  auto range = [&](tabs::TabInterface* t) {
    const int index = model_->GetIndexOfTab(t);
    if (!t->GetSplit()) {
      return std::pair(index, index);
    }
    const gfx::Range split =
        model_->GetSplitData(*t->GetSplit())->GetIndexRange();
    return std::pair(static_cast<int>(split.start()),
                     static_cast<int>(split.end()) - 1);
  };
  const auto [first, last] = range(tab);
  const auto [anchor_first, anchor_last] = range(anchor);
  if (first == TabStripModel::kNoTab || anchor_first == TabStripModel::kNoTab) {
    return;
  }
  // Final index of the moved block, once taken out of the strip.
  int to = after ? anchor_last + 1 : anchor_first;
  if (first < to) {
    to -= last - first + 1;
  }
  if (to == first) {
    return;
  }
  if (tab->GetSplit()) {
    model_->MoveSplitTo(*tab->GetSplit(), to, /*pinned=*/false,
                        /*group_id=*/std::nullopt);
  } else {
    model_->MoveWebContentsAt(first, to, /*select_after_move=*/false);
  }
}

std::string SpacesController::TopicOf(tabs::TabInterface* tab) const {
  return tab ? spaces::GetTabValue(tab->GetHandle(), spaces::kTopicKey)
                   .value_or("")
             : std::string();
}

namespace {

// A tab's value, written to the session of the window it is in.
void SetTopicValue(tabs::TabInterface* tab, const std::string& topic) {
  if (SpacesController* owner = SpacesController::OwnerOf(tab)) {
    owner->SetTabTopicValue(tab, topic);
  }
}

}  // namespace

void SpacesController::SetTabTopicValue(tabs::TabInterface* tab,
                                        const std::string& topic) {
  SetTabValue(tab, spaces::kTopicKey, topic);
}

void SpacesController::SetTopic(tabs::TabInterface* tab,
                                const std::string& topic) {
  if (!tab) {
    return;
  }
  // A split's pages together.
  std::vector<tabs::TabInterface*> pages = SplitTabsOf(tab);
  if (pages.empty()) {
    pages.push_back(tab);
  }
  for (tabs::TabInterface* page : pages) {
    SetTopicValue(page, topic);
  }
  OrderTopicsSoon();
}

void SpacesController::SetTopics(
    const std::vector<std::pair<std::string,
                                std::vector<tabs::TabInterface*>>>& groups) {
  const std::vector<tabs::TabInterface*> today = SharedTodayTabs();
  for (tabs::TabInterface* tab : today) {
    SetTopicValue(tab, "");
  }
  // A split once (its first page).
  auto unit = [&](tabs::TabInterface* tab) {
    const std::vector<tabs::TabInterface*> pages = SplitTabsOf(tab);
    return pages.empty() ? tab : pages.front();
  };
  std::vector<std::string> names;
  std::set<tabs::TabInterface*> in_group;
  for (const auto& [name, members] : groups) {
    std::vector<tabs::TabInterface*> units;
    for (tabs::TabInterface* tab : today) {
      if (std::ranges::contains(members, tab) &&
          !std::ranges::contains(units, unit(tab)) &&
          !in_group.contains(unit(tab))) {
        units.push_back(unit(tab));
      }
    }
    if (name.empty() || units.size() < 2) {
      continue;
    }
    for (tabs::TabInterface* tab : units) {
      in_group.insert(tab);
      std::vector<tabs::TabInterface*> pages = SplitTabsOf(tab);
      if (pages.empty()) {
        pages.push_back(tab);
      }
      for (tabs::TabInterface* page : pages) {
        SetTopicValue(page, name);
      }
    }
    names.push_back(name);
  }
  // The tabs of no group first, then the groups in the given order.
  OrderTopics(names);
  NotifyChanged();
}

void SpacesController::Ungroup(const std::string& topic) {
  if (topic.empty()) {
    return;
  }
  for (tabs::TabInterface* tab : SharedTodayTabs()) {
    if (TopicOf(tab) == topic) {
      SetTopicValue(tab, "");
    }
  }
  OrderTopics();
  NotifyChanged();
}

void SpacesController::CloseTopic(const std::string& topic) {
  if (topic.empty()) {
    return;
  }
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : SharedTodayTabs()) {
    if (TopicOf(tab) == topic) {
      handles.push_back(tab->GetHandle());
    }
  }
  for (tabs::TabHandle handle : handles) {
    if (tabs::TabInterface* tab = handle.Get()) {
      CloseTab(tab);
    }
  }
}

void SpacesController::RenameTopic(const std::string& topic,
                                   const std::string& name) {
  std::u16string wanted;
  base::TrimWhitespace(base::UTF8ToUTF16(name), base::TRIM_ALL, &wanted);
  std::string new_name = base::UTF16ToUTF8(wanted);
  if (topic.empty() || new_name.empty() || new_name == topic) {
    return;
  }
  const std::vector<tabs::TabInterface*> today = SharedTodayTabs();
  // Another group's name: into that group.
  for (tabs::TabInterface* tab : today) {
    const std::string other = TopicOf(tab);
    if (!other.empty() && other != topic &&
        base::i18n::FoldCase(base::UTF8ToUTF16(other)) ==
            base::i18n::FoldCase(wanted)) {
      new_name = other;
      break;
    }
  }
  for (tabs::TabInterface* tab : today) {
    if (TopicOf(tab) == topic) {
      SetTopicValue(tab, new_name);
    }
  }
  OrderTopics();
  NotifyChanged();
}

void SpacesController::MoveToTopic(tabs::TabInterface* tab,
                                   const std::string& topic) {
  if (!tab || topic.empty()) {
    return;
  }
  std::vector<tabs::TabInterface*> pages = SplitTabsOf(tab);
  if (pages.empty()) {
    pages.push_back(tab);
  }
  // After the group's last tab.
  tabs::TabInterface* last = nullptr;
  for (tabs::TabInterface* t : SharedTodayTabs()) {
    if (TopicOf(t) == topic && !std::ranges::contains(pages, t)) {
      last = t;
    }
  }
  if (last) {
    MoveTabNextTo(tab, last, /*after=*/true);
  }
  SetTopic(tab, topic);
}

void SpacesController::OrderTopicsSoon() {
  if (order_topics_posted_) {
    return;
  }
  order_topics_posted_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<SpacesController> self) {
                       if (self) {
                         self->order_topics_posted_ = false;
                         self->OrderTopics();
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

void SpacesController::OrderTopics(const std::vector<std::string>& first) {
  // Only "Ranger", a drop into a group and "Dégrouper" come here: the tabs
  // of no group first, then each group's together (the `first` ones in
  // that order, then the others in the order they first come), every
  // window's tabs as one list (a split once, its first page).
  for (SpacesController* window : ProfileWindows()) {
    window->TakePlaces();
  }
  const std::vector<tabs::TabInterface*> today = SharedTodayTabs();
  std::vector<tabs::TabInterface*> units;
  for (tabs::TabInterface* tab : today) {
    const std::vector<tabs::TabInterface*> pages = SplitTabsOf(tab);
    if (pages.empty() || pages.front() == tab) {
      units.push_back(tab);
    }
  }
  std::vector<tabs::TabInterface*> order;
  std::vector<std::string> topics;
  for (const std::string& topic : first) {
    if (!topic.empty() && !std::ranges::contains(topics, topic)) {
      topics.push_back(topic);
    }
  }
  for (tabs::TabInterface* tab : units) {
    const std::string topic = TopicOf(tab);
    if (topic.empty()) {
      order.push_back(tab);
    } else if (!std::ranges::contains(topics, topic)) {
      topics.push_back(topic);
    }
  }
  for (const std::string& topic : topics) {
    for (tabs::TabInterface* tab : units) {
      if (TopicOf(tab) == topic) {
        order.push_back(tab);
      }
    }
  }
  if (order == units || order.empty()) {
    return;
  }
  // The places these tabs have in the list, filled again in that order.
  std::vector<tabs::TabHandle>& list = SharedOrder(profile());
  std::vector<tabs::TabHandle> handles;
  std::vector<size_t> slots;
  for (tabs::TabInterface* tab : order) {
    std::vector<tabs::TabInterface*> pages = SplitTabsOf(tab);
    if (pages.empty()) {
      pages.push_back(tab);
    }
    for (tabs::TabInterface* page : pages) {
      if (const size_t rank = RankIn(list, page); rank < list.size()) {
        handles.push_back(page->GetHandle());
        slots.push_back(rank);
      }
    }
  }
  std::ranges::sort(slots);
  for (size_t i = 0; i < slots.size(); ++i) {
    list[slots[i]] = handles[i];
  }
  ArrangeStrips();
}

std::string SpacesController::FolderNamed(const std::string& name) {
  spaces::PinnedTree& tree = mutable_active_space().pinned;
  for (const spaces::PinnedEntry& entry : tree) {
    if (entry.is_folder() && entry.title == name) {
      return entry.id;
    }
  }
  spaces::PinnedEntry folder = spaces::PinnedEntry::Folder(name);
  const std::string id = folder.id;
  tree.insert(tree.begin(), std::move(folder));
  SaveSpaces();
  return id;
}

void SpacesController::NewFolder(const std::string& parent_id) {
  spaces::PinnedTree& tree = mutable_active_space().pinned;
  spaces::PinnedEntry folder =
      spaces::PinnedEntry::Folder(base::UTF16ToUTF8(Tr(u"Nouveau dossier")));
  entry_to_rename_ = folder.id;
  if (spaces::PinnedEntry* parent =
          parent_id.empty() ? nullptr : spaces::FindEntry(tree, parent_id)) {
    parent->expanded = true;
    spaces::AddEntry(tree, std::move(folder), parent_id);
  } else {
    // At the top of the pinned sites, as the prototype's "+".
    tree.insert(tree.begin(), std::move(folder));
  }
  SaveSpaces();
}

namespace {

bool HasUrl(const spaces::PinnedTree& tree, const std::string& url) {
  return std::ranges::any_of(tree, [&](const spaces::PinnedEntry& entry) {
    return entry.is_folder() ? HasUrl(entry.children, url) : entry.url == url;
  });
}

// `from`'s entries not in `into` yet (a folder of the same name takes the
// new sites of its namesake); the number of sites added.
size_t MergePinned(spaces::PinnedTree& into,
                   const spaces::PinnedTree& from,
                   const spaces::PinnedTree& whole) {
  size_t added = 0;
  for (const spaces::PinnedEntry& entry : from) {
    if (!entry.is_folder()) {
      if (!HasUrl(whole, entry.url)) {
        into.push_back(entry);
        ++added;
      }
      continue;
    }
    auto it = std::ranges::find_if(into, [&](const spaces::PinnedEntry& e) {
      return e.is_folder() && e.title == entry.title;
    });
    if (it == into.end()) {
      spaces::PinnedEntry folder = entry;
      folder.children.clear();
      into.push_back(std::move(folder));
      it = std::prev(into.end());
    }
    added += MergePinned(it->children, entry.children, whole);
  }
  return added;
}

size_t CountSites(const spaces::PinnedTree& tree) {
  size_t count = 0;
  for (const spaces::PinnedEntry& entry : tree) {
    count += entry.is_folder() ? CountSites(entry.children) : 1;
  }
  return count;
}

}  // namespace

std::string SpacesController::NewTabProfile() const {
  return active_space().profile;
}

std::string SpacesController::ExpectedProfile(tabs::TabInterface* tab) const {
  // A shared favorite is of a profile, not of a Space.
  if (const spaces::Favorite* favorite = FavoriteOf(tab)) {
    for (const spaces::Space& space : spaces_) {
      if (FavoriteScope(space.id) == favorite->space_id) {
        return space.profile;
      }
    }
  }
  const std::string space = SpaceOf(tab);
  auto it = std::ranges::find(spaces_, space, &spaces::Space::id);
  return it != spaces_.end() ? it->profile : std::string();
}

std::string SpacesController::SpaceOfNewTab(content::WebContents* contents) {
  const std::string profile_id =
      profiles::IdOf(contents->GetBrowserContext());
  if (profile()->IsOffTheRecord() ||
      profile_id == spaces::ProfileOfTab(profile()->GetPrefs(),
                                         active_space_id_, std::string())) {
    return active_space_id_;
  }
  // The page that opened it, even without a window.opener ("noopener").
  content::WebContents* opener =
      contents->HasOpener()
          ? content::WebContents::FromRenderFrameHost(contents->GetOpener())
          : contents->GetFirstWebContentsInLiveOriginalOpenerChain();
  // A page of the common profile nothing opened: meant for the shown Space.
  if (!opener && profile_id.empty()) {
    return active_space_id_;
  }
  std::string found;
  if (const int index = opener ? model_->GetIndexOfWebContents(opener)
                               : TabStripModel::kNoTab;
      index != TabStripModel::kNoTab) {
    found = SpaceOf(model_->GetTabAtIndex(index));
  }
  std::string first;
  for (const spaces::Space& space : spaces_) {
    if (space.profile != profile_id) {
      continue;
    }
    if (space.id == found) {
      return found;
    }
    if (first.empty()) {
      first = space.id;
    }
  }
  return first.empty() ? active_space_id_ : first;
}

void SpacesController::EnsureProfile(tabs::TabHandle handle) {
  tabs::TabInterface* tab = handle.Get();
  if (!tab || model_->GetIndexOfTab(tab) == TabStripModel::kNoTab ||
      profile()->IsOffTheRecord()) {
    return;
  }
  content::WebContents* old_contents = tab->GetContents();
  TagHistory(tab);
  Profile* context = profiles::Find(profile(), ExpectedProfile(tab));
  if (!context || old_contents->GetBrowserContext() == context) {
    return;
  }
  // Its history, without the pages' state (it belongs to the old profile).
  content::NavigationController& old_controller =
      old_contents->GetController();
  std::vector<std::unique_ptr<content::NavigationEntry>> entries;
  // Those up to the page shown.
  size_t up_to_committed = 0;
  for (int i = 0; i < old_controller.GetEntryCount(); ++i) {
    content::NavigationEntry* old_entry = old_controller.GetEntryAtIndex(i);
    // The blank entry a tab begins with is no page to go back to.
    if (old_entry->IsInitialEntry()) {
      continue;
    }
    std::unique_ptr<content::NavigationEntry> entry =
        content::NavigationEntry::Create();
    entry->SetURL(old_entry->GetURL());
    entry->SetVirtualURL(old_entry->GetVirtualURL());
    entry->SetTitle(old_entry->GetTitle());
    entry->SetTransitionType(ui::PAGE_TRANSITION_RELOAD);
    entries.push_back(std::move(entry));
    if (i <= old_controller.GetLastCommittedEntryIndex()) {
      up_to_committed = entries.size();
    }
  }
  int selected = std::max<int>(0, up_to_committed - 1);
  // A tab just opened (a link opened in a new tab) has its page still on
  // the way: it comes along, as the page shown.
  if (content::NavigationEntry* pending = old_controller.GetPendingEntry();
      pending && old_controller.GetPendingEntryIndex() == -1 &&
      pending->GetURL().is_valid()) {
    std::unique_ptr<content::NavigationEntry> entry =
        content::NavigationEntry::Create();
    entry->SetURL(pending->GetURL());
    entry->SetVirtualURL(pending->GetVirtualURL());
    entry->SetReferrer(pending->GetReferrer());
    entry->SetTransitionType(ui::PAGE_TRANSITION_LINK);
    entries.resize(up_to_committed);
    entries.push_back(std::move(entry));
    selected = entries.size() - 1;
  }
  const GURL url = entries.empty() ? GURL() : entries[selected]->GetURL();
  content::WebContents::CreateParams params(
      context, content::SiteInstance::CreateForURL(context, url));
  params.initially_hidden = !IsShown(tab);
  std::unique_ptr<content::WebContents> contents =
      content::WebContents::Create(params);
  if (!entries.empty()) {
    contents->GetController().Restore(
        selected, content::RestoreType::kRestored, &entries);
  }
  std::unique_ptr<content::WebContents> gone =
      model_->DiscardWebContents(old_contents, std::move(contents));
  TagHistory(tab);
  // The shown one loads now; the others when shown, as sleeping tabs.
  if (IsShown(tab)) {
    tab->GetContents()->GetController().LoadIfNecessary();
  }
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                             std::move(gone));
}

void SpacesController::TagHistory(tabs::TabInterface* tab) {
  if (auto* helper = HistoryTabHelper::FromWebContents(tab->GetContents())) {
    helper->SetAppId(IsSharedFavoriteTab(tab)
                         ? std::nullopt
                         : std::make_optional(spaces::kHistoryTagPrefix +
                                              SpaceOf(tab)));
  }
}

void SpacesController::EnsureProfiles() {
  std::vector<tabs::TabHandle> tabs;
  for (int i = 0; i < model_->count(); ++i) {
    tabs.push_back(model_->GetTabAtIndex(i)->GetHandle());
  }
  for (tabs::TabHandle tab : tabs) {
    EnsureProfile(tab);
  }
}

void SpacesController::SetSpaceProfile(const std::string& space_id,
                                       const std::string& profile_id) {
  // Loaded first: its tabs open again in it at once.
  profiles::Load(
      profile(), profile_id,
      base::BindOnce(
          [](base::WeakPtr<SpacesController> self, std::string space_id,
             std::string profile_id, Profile* loaded) {
            if (!self || !loaded) {
              return;
            }
            auto it =
                std::ranges::find(self->spaces_, space_id, &spaces::Space::id);
            if (it == self->spaces_.end() || it->profile == profile_id) {
              return;
            }
            self->ShareFavoritesWith(profile_id);
            // Saved before it changes here: every window, this one too,
            // moves its favorites' tabs and opens the Space's again in the
            // profile (OnSpacesPrefChanged).
            std::vector<spaces::Space> spaces = self->spaces_;
            spaces[it - self->spaces_.begin()].profile = profile_id;
            spaces::SaveSpaces(self->profile()->GetPrefs(), spaces);
          },
          weak_factory_.GetWeakPtr(), space_id, profile_id));
}

void SpacesController::ShareFavoritesWith(const std::string& profile_id) {
  const std::string scope = spaces::SharedFavoritesOf(profile_id);
  if (scope.empty() || std::ranges::contains(all_favorites_, scope,
                                             &spaces::Favorite::space_id)) {
    return;
  }
  std::vector<spaces::Favorite> copies;
  for (const spaces::Favorite& shared : all_favorites_) {
    if (shared.space_id.empty()) {
      spaces::Favorite copy = spaces::MakeFavorite(shared.title, shared.url);
      copy.size = shared.size;
      copy.space_id = scope;
      copies.push_back(std::move(copy));
    }
  }
  if (!copies.empty()) {
    std::ranges::move(copies, std::back_inserter(all_favorites_));
    spaces::SaveFavorites(profile()->GetPrefs(), all_favorites_);
  }
}

std::vector<spaces::SpaceProfile> SpacesController::SpaceProfiles() const {
  return spaces::LoadSpaceProfiles(
      const_cast<SpacesController*>(this)->profile()->GetPrefs());
}

std::string SpacesController::AddSpaceProfile(const std::string& name) {
  std::vector<spaces::SpaceProfile> all = SpaceProfiles();
  // Short: it names a folder.
  const std::string id =
      base::Uuid::GenerateRandomV4().AsLowercaseString().substr(0, 8);
  all.push_back({id, name});
  spaces::SaveSpaceProfiles(profile()->GetPrefs(), all);
  return id;
}

std::string SpacesController::FreeProfileName(const std::string& wanted) const {
  const std::vector<spaces::SpaceProfile> all = SpaceProfiles();
  std::string name = wanted;
  for (int n = 2;
       FoldedName(name) == FoldedName(base::UTF16ToUTF8(Tr(u"Commun"))) ||
       std::ranges::any_of(all,
                           [&](const spaces::SpaceProfile& each) {
                             return FoldedName(each.name) == FoldedName(name);
                           });
       ++n) {
    name = base::StrCat({wanted, " ", base::NumberToString(n)});
  }
  return name;
}

void SpacesController::DeleteSpaceProfile(const std::string& id) {
  if (id.empty()) {
    return;
  }
  PrefService* prefs = profile()->GetPrefs();
  std::vector<spaces::Space> spaces = spaces_;
  for (spaces::Space& space : spaces) {
    if (space.profile == id) {
      space.profile.clear();
    }
  }
  // Every window opens their tabs again in the common profile (posted).
  spaces::SaveSpaces(prefs, spaces);
  if (std::erase_if(all_favorites_, [&](const spaces::Favorite& favorite) {
        return favorite.space_id == spaces::SharedFavoritesOf(id);
      }) > 0) {
    spaces::SaveFavorites(prefs, all_favorites_);
  }
  std::vector<spaces::SpaceProfile> all = SpaceProfiles();
  std::erase_if(all, [&](const spaces::SpaceProfile& each) {
    return each.id == id;
  });
  spaces::SaveSpaceProfiles(prefs, all);
  // Once they are gone from it.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<Profile> profile, const std::string& id) {
                       if (profile) {
                         profiles::Delete(profile.get(), id);
                       }
                     },
                     profile()->GetWeakPtr(), id));
}

void SpacesController::RenameSpaceProfile(const std::string& id,
                                          const std::string& name) {
  std::vector<spaces::SpaceProfile> all = SpaceProfiles();
  auto it = std::ranges::find(all, id, &spaces::SpaceProfile::id);
  if (it == all.end() || name.empty()) {
    return;
  }
  it->name = name;
  spaces::SaveSpaceProfiles(profile()->GetPrefs(), all);
  NotifyChanged();
}

void SpacesController::SetSpaceSearch(const std::string& space_id,
                                      const std::string& keyword) {
  auto it = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  if (it == spaces_.end() || it->search == keyword) {
    return;
  }
  it->search = keyword;
  SaveSpaces();
  NotifyChanged();
}

void SpacesController::SetSearchEngine(const std::string& keyword) {
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(browser_->GetProfile());
  if (!service) {
    return;
  }
  for (const TemplateURL* engine : SearchEngines()) {
    if (base::UTF16ToUTF8(engine->keyword()) == keyword &&
        engine != service->GetDefaultSearchProvider()) {
      service->SetUserSelectedDefaultSearchProvider(
          const_cast<TemplateURL*>(engine));
      profiles::ShareSearchEngine(profile());
      break;
    }
  }
  bool changed = false;
  for (spaces::Space& space : spaces_) {
    changed |= !space.search.empty();
    space.search.clear();
  }
  if (changed) {
    SaveSpaces();
  }
  NotifyChanged();
}

void SpacesController::AdoptSpaceSearch() {
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(browser_->GetProfile());
  if (!service || !service->loaded()) {
    return;
  }
  std::string keyword = active_space().search;
  for (const spaces::Space& space : spaces_) {
    if (keyword.empty()) {
      keyword = space.search;
    }
  }
  if (!keyword.empty()) {
    SetSearchEngine(keyword);
  }
}

std::vector<const TemplateURL*> SpacesController::SearchEngines() const {
  std::vector<const TemplateURL*> engines;
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(browser_->GetProfile());
  if (!service) {
    return engines;
  }
  const TemplateURL* fallback = service->GetDefaultSearchProvider();
  if (fallback) {
    engines.push_back(fallback);
  }
  for (const TemplateURL* engine : service->GetTemplateURLs()) {
    if (engine != fallback && engine->type() == TemplateURL::NORMAL &&
        engine->starter_pack_id() ==
            template_url_starter_pack_data::StarterPackId::kNone &&
        (engine->prepopulate_id() > 0 ||
         engine->is_active() == TemplateURLData::ActiveStatus::kTrue) &&
        engine->url_ref().SupportsReplacement(service->search_terms_data())) {
      engines.push_back(engine);
    }
  }
  return engines;
}

const TemplateURL* SpacesController::SearchEngine() const {
  return SearchEngineFor(active_space_id_);
}

const TemplateURL* SpacesController::SearchEngineFor(
    const std::string& space_id) const {
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(browser_->GetProfile());
  if (!service) {
    return nullptr;
  }
  auto space = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  const std::string keyword =
      space != spaces_.end() ? space->search : std::string();
  if (!keyword.empty()) {
    for (const TemplateURL* engine : SearchEngines()) {
      if (base::UTF16ToUTF8(engine->keyword()) == keyword) {
        return engine;
      }
    }
  }
  return service->GetDefaultSearchProvider();
}

// static
std::optional<GURL> SpacesController::SpaceSearchUrl(
    content::WebContents* contents,
    const GURL& url) {
  tabs::TabInterface* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  if (!tab) {
    return std::nullopt;
  }
  SpacesController* controller =
      tab->GetBrowserWindowInterface()
          ? FromWindow(tab->GetBrowserWindowInterface())
          : nullptr;
  TemplateURLService* service =
      controller ? TemplateURLServiceFactory::GetForProfile(
                       controller->browser_->GetProfile())
                 : nullptr;
  const TemplateURL* fallback =
      service ? service->GetDefaultSearchProvider() : nullptr;
  const TemplateURL* engine =
      fallback ? controller->SearchEngineFor(controller->SpaceOf(tab))
               : nullptr;
  std::u16string terms;
  if (!engine || engine == fallback ||
      !fallback->ExtractSearchTermsFromURL(url, service->search_terms_data(),
                                           &terms) ||
      terms.empty()) {
    return GURL();
  }
  return GURL(engine->url_ref().ReplaceSearchTerms(
      TemplateURLRef::SearchTermsArgs(terms), service->search_terms_data()));
}

GURL SpacesController::SearchUrl(const std::u16string& terms) const {
  const TemplateURL* engine = SearchEngine();
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(browser_->GetProfile());
  if (!engine || !service) {
    return GURL();
  }
  return GURL(engine->url_ref().ReplaceSearchTerms(
      TemplateURLRef::SearchTermsArgs(terms), service->search_terms_data()));
}

void SpacesController::OpenInNewTab(const GURL& url) {
  content::WebContents* contents = chrome::AddSelectedTabWithURL(
      browser_, url, ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  if (tabs::TabInterface* tab =
          contents ? tabs::TabInterface::MaybeGetFromContents(contents)
                   : nullptr) {
    SetTabValue(tab, kSpaceKey, active_space_id_);
  }
  if (browser_->GetWindow()) {
    browser_->GetWindow()->Activate();
  }
}

std::vector<GURL> SpacesController::ShownPages() const {
  tabs::TabInterface* active = ActiveTab();
  if (!active) {
    return {};
  }
  std::vector<GURL> urls;
  for (tabs::TabInterface* tab :
       active->IsSplit() ? SplitTabsOf(active) : std::vector{active}) {
    const GURL url = tab->GetContents()->GetLastCommittedURL().is_valid()
                         ? tab->GetContents()->GetLastCommittedURL()
                         : tab->GetContents()->GetVisibleURL();
    if (url.is_valid()) {
      urls.push_back(url);
    }
  }
  return urls;
}

void SpacesController::ShowPages(const std::vector<GURL>& urls,
                                 bool stacked) {
  auto page_of = [](tabs::TabInterface* tab) {
    const GURL url = tab->GetContents()->GetLastCommittedURL();
    return (url.is_valid() ? url : tab->GetContents()->GetVisibleURL())
        .GetWithoutRef();
  };
  std::vector<tabs::TabInterface*> tabs;
  for (const GURL& url : urls) {
    if (!url.is_valid()) {
      continue;
    }
    const GURL page = url.GetWithoutRef();
    tabs::TabInterface* found = nullptr;
    // An open tab of the Space (or a favorite's) on that page.
    for (int i = 0; !found && i < model_->count(); ++i) {
      tabs::TabInterface* tab = model_->GetTabAtIndex(i);
      if (!std::ranges::contains(tabs, tab) &&
          (SpaceOf(tab) == active_space_id_ || IsSharedFavoriteTab(tab)) &&
          page_of(tab) == page) {
        found = tab;
      }
    }
    // Its pinned site.
    if (!found) {
      const std::string entry_id = SiteEntryFor(active_space().pinned, page);
      if (!entry_id.empty()) {
        OpenEntry(entry_id);
        found = TabForEntry(entry_id);
      }
    }
    if (!found) {
      OpenInNewTab(url);
      found = ActiveTab();
    }
    if (found && !std::ranges::contains(tabs, found)) {
      tabs.push_back(found);
    }
  }
  if (tabs.empty()) {
    return;
  }
  tabs::TabInterface* first = tabs.front();
  if (tabs.size() == 1 || SplitTabsOf(first) == tabs) {
    ActivateTab(first);
  } else {
    // A new split of these pages (they leave theirs).
    for (tabs::TabInterface* tab : tabs) {
      if (tab->IsSplit()) {
        RemoveFromSplit(tab);
      }
    }
    ActivateTab(first);
    if (!CanSplit(first, tabs[1])) {
      return;
    }
    SplitTabs(first, tabs[1]);
    for (size_t i = 2; i < tabs.size() && i < 4; ++i) {
      if (CanJoinSplit(tabs[i])) {
        JoinSplit(tabs[i], tabs[i - 1], SplitSide::kRight);
      }
    }
  }
  if (tabs.size() == 2 && first->IsSplit() &&
      IsSplitStacked(first) != stacked) {
    ToggleSplitLayout(first);
  }
}

void SpacesController::OpenInSpace(const std::string& space_id,
                                   const GURL& url) {
  // Shown first: the new tab is the Space's, in its profile.
  if (HasSpace(space_id)) {
    SetActiveSpace(space_id);
  }
  OpenInNewTab(url);
}

void SpacesController::AdoptInSpace(
    std::unique_ptr<content::WebContents> contents,
    const std::string& space_id) {
  if (HasSpace(space_id)) {
    SetActiveSpace(space_id);
  }
  // Inserted in the active Space (OnTabStripModelChanged).
  model_->AddWebContents(std::move(contents), -1, ui::PAGE_TRANSITION_LINK,
                         AddTabTypes::ADD_ACTIVE);
  if (browser_->GetWindow()) {
    browser_->GetWindow()->Show();
    browser_->GetWindow()->Activate();
  }
}

bool SpacesController::CanSplitNextToShown() const {
  tabs::TabInterface* shown = ActiveTab();
  return shown && !IsHomeTab(shown) &&
         SplitTabsOf(shown).size() < kMaxSplitPages;
}

void SpacesController::AdoptNextToShown(
    std::unique_ptr<content::WebContents> contents) {
  if (!CanSplitNextToShown()) {
    AdoptInSpace(std::move(contents), active_space_id_);
    return;
  }
  tabs::TabInterface* shown = ActiveTab();
  content::WebContents* raw = contents.get();
  // In the background: the shown page is the one to split.
  model_->AddWebContents(std::move(contents), -1, ui::PAGE_TRANSITION_LINK,
                         AddTabTypes::ADD_NONE);
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(raw);
  if (!tab) {
    return;
  }
  // A favorite's split holds its own pages only.
  if (IsFavoriteTab(shown)) {
    AddToFavorite(*spaces::GetTabValue(shown->GetHandle(), kFavoriteKey), tab,
                  /*show=*/false);
  }
  InsertInSplit(tab, shown, SplitSide::kRight);
  if (browser_->GetWindow()) {
    browser_->GetWindow()->Show();
    browser_->GetWindow()->Activate();
  }
}

// static
std::optional<SpacesController::ImportedSpaces>
SpacesController::ReadArcSpaces() {
  std::string json;
  if (!base::ReadFileToString(spaces::ArcSidebarPath(), &json)) {
    return std::nullopt;
  }
  std::optional<spaces::ArcImport> arc = spaces::ParseArcSidebar(json);
  if (!arc) {
    return std::nullopt;
  }
  // Arc's icons: its sites show theirs before they are opened.
  std::vector<GURL> pages;
  for (const spaces::Space& space : arc->spaces) {
    std::ranges::move(spaces::SiteUrls(space.pinned),
                      std::back_inserter(pages));
  }
  for (const spaces::Favorite& favorite : arc->favorites) {
    pages.emplace_back(favorite.url);
  }
  for (const auto& favorites : arc->space_favorites) {
    for (const spaces::Favorite& favorite : favorites) {
      pages.emplace_back(favorite.url);
    }
  }
  const base::FilePath profile =
      spaces::ChromiumProfile(spaces::ArcSidebarPath().DirName().Append(
          "User Data"));
  std::vector<spaces::SiteIcon> icons =
      profile.empty() ? std::vector<spaces::SiteIcon>()
                      : spaces::ReadChromiumIcons(
                            profile.Append("Favicons"), pages);
  // The profiles of the other Spaces than the first one's.
  std::map<std::string, std::string> names = importer::ArcProfileNames();
  const std::string& first = arc->profile_folders.front();
  std::erase_if(names, [&](const auto& each) {
    return first.empty() || each.first == first ||
           !std::ranges::contains(arc->profile_folders, each.first);
  });
  return ImportedSpaces{std::move(*arc), std::move(icons), std::move(names)};
}

void SpacesController::ImportFromArc(
    base::OnceCallback<void(std::optional<ArcImportResult>)> done) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&SpacesController::ReadArcSpaces),
      base::BindOnce(
          [](base::WeakPtr<SpacesController> self,
             base::OnceCallback<void(std::optional<ArcImportResult>)> done,
             std::optional<ImportedSpaces> read) {
            if (!self || !read) {
              std::move(done).Run(std::nullopt);
              return;
            }
            std::move(done).Run(self->AddImportedSpaces(*std::move(read)));
          },
          weak_factory_.GetWeakPtr(), std::move(done)));
}

SpacesController::ArcImportResult SpacesController::AddImportedSpaces(
    ImportedSpaces read) {
  spaces::ArcImport& imported = read.spaces;
  StoreSiteIcons(std::move(read.icons));
  ArcImportResult result;
  // Bro's first-run Spaces ("Perso", "Travail"), still untouched
  // (no pinned site, nothing renamed): Arc's take their place,
  // unless one has their name.
  const bool untouched_defaults =
      !imported.spaces.empty() && spaces_.size() <= 2 &&
      std::ranges::all_of(spaces_, [](const spaces::Space& s) {
        return s.pinned.empty() && !s.own_favorites &&
               (s.name == base::UTF16ToUTF8(Tr(u"Perso")) ||
                s.name == base::UTF16ToUTF8(Tr(u"Travail")));
      });
  // Merged by name (case and accents aside) with the Spaces Bro
  // had before, never with another of Arc's: two Arc Spaces of
  // one name stay two.
  const std::vector<std::string> before = [&] {
    std::vector<std::string> ids;
    for (const spaces::Space& space : spaces_) {
      ids.push_back(space.id);
    }
    return ids;
  }();
  // Arc's profiles, each a profile of Bro's: by its name, for one imported
  // before.
  std::map<std::string, std::string> made;
  auto profile_of = [&](size_t i) {
    const std::string folder = i < imported.profile_folders.size()
                                   ? imported.profile_folders[i]
                                   : std::string();
    auto name = read.profile_names.find(folder);
    if (name == read.profile_names.end() || profile()->IsOffTheRecord()) {
      return std::string();
    }
    std::string& id = made[folder];
    if (id.empty()) {
      const std::string wanted =
          name->second.empty() ? imported.spaces[i].name : name->second;
      for (const spaces::SpaceProfile& each : SpaceProfiles()) {
        if (FoldedName(each.name) == FoldedName(wanted)) {
          id = each.id;
        }
      }
      if (id.empty()) {
        id = AddSpaceProfile(FreeProfileName(wanted));
      }
    }
    return id;
  };
  // The common profile's favorites are its Spaces', not those of Arc's
  // default profile, when they differ.
  if (!read.profile_names.empty() && !imported.space_favorites.empty()) {
    imported.favorites = imported.space_favorites.front();
    for (spaces::Favorite& favorite : imported.favorites) {
      favorite.id = spaces::MakeFavorite(favorite.title, favorite.url).id;
    }
  }
  std::set<std::string> matched;
  // The Bro Space each Arc Space went to.
  std::vector<std::string> targets;
  for (size_t i = 0; i < imported.spaces.size(); ++i) {
    spaces::Space& arc_space = imported.spaces[i];
    auto it = std::ranges::find_if(
        spaces_, [&](const spaces::Space& s) {
          return std::ranges::contains(before, s.id) &&
                 !matched.contains(s.id) &&
                 FoldedName(s.name) == FoldedName(arc_space.name);
        });
    if (it != spaces_.end()) {
      matched.insert(it->id);
    }
    if (it == spaces_.end()) {
      // A name already taken (another of Arc's): "Travail 2".
      std::string name = arc_space.name;
      for (int n = 2;
           std::ranges::any_of(spaces_,
                               [&](const spaces::Space& s) {
                                 return FoldedName(s.name) ==
                                        FoldedName(name);
                               });
           ++n) {
        name = arc_space.name + " " + base::NumberToString(n);
      }
      arc_space.name = std::move(name);
      arc_space.profile = profile_of(i);
      // Its own favorites when its Arc profile's are not the
      // shared ones.
      arc_space.own_favorites =
          i < imported.space_favorites.size() &&
          arc_space.profile.empty() &&
          !std::ranges::equal(imported.space_favorites[i],
                              imported.favorites, {},
                              &spaces::Favorite::url,
                              &spaces::Favorite::url);
      result.pinned += CountSites(arc_space.pinned);
      targets.push_back(arc_space.id);
      spaces_.push_back(std::move(arc_space));
      ++result.spaces;
      continue;
    }
    targets.push_back(it->id);
    // One the user already had keeps its profile.
    if (untouched_defaults) {
      it->profile = profile_of(i);
    }
    const spaces::PinnedTree whole = it->pinned;
    result.pinned += MergePinned(it->pinned, arc_space.pinned, whole);
  }
  if (untouched_defaults && !targets.empty()) {
    // The first-run Spaces no Arc Space went to go; their tabs
    // join Arc's first, which is shown if one of them was.
    std::vector<std::string> dropped;
    for (const std::string& id : before) {
      if (!matched.contains(id)) {
        dropped.push_back(id);
      }
    }
    std::erase_if(spaces_, [&](const spaces::Space& s) {
      return std::ranges::contains(dropped, s.id);
    });
    for (int t = 0; t < model_->count(); ++t) {
      tabs::TabInterface* tab = model_->GetTabAtIndex(t);
      if (std::ranges::contains(dropped, SpaceOf(tab))) {
        SetTabValue(tab, kSpaceKey, targets.front());
      }
    }
    if (std::ranges::contains(dropped, active_space_id_)) {
      SetActiveSpace(targets.front());
    }
  }
  SaveSpaces();
  // Both lists, whatever each Space shows: one choosing its own
  // later has its Arc profile's grid. The ones shown now are
  // counted.
  auto add = [&](std::vector<spaces::Favorite>& favorites,
                 const std::string& space_id) {
    for (spaces::Favorite& favorite : favorites) {
      const GURL url(favorite.url);
      const bool known = std::ranges::any_of(
          all_favorites_, [&](const spaces::Favorite& f) {
            return f.space_id == space_id &&
                   net::registry_controlled_domains::
                       SameDomainOrHost(
                           GURL(f.url), url,
                           net::registry_controlled_domains::
                               INCLUDE_PRIVATE_REGISTRIES);
          });
      if (!known && url.is_valid()) {
        favorite.space_id = space_id;
        all_favorites_.push_back(std::move(favorite));
        if (IsShownFavoriteList(space_id)) {
          ++result.favorites;
        }
      }
    }
  };
  add(imported.favorites, std::string());
  for (size_t i = 0; i < imported.space_favorites.size() &&
                     i < targets.size();
       ++i) {
    auto it = std::ranges::find(spaces_, targets[i], &spaces::Space::id);
    const std::string profile_id =
        it == spaces_.end() ? std::string() : it->profile;
    add(imported.space_favorites[i],
        profile_id.empty() ? targets[i]
                           : spaces::SharedFavoritesOf(profile_id));
    if (!profile_id.empty() && i < imported.profile_folders.size()) {
      result.profiles.emplace(imported.profile_folders[i], profile_id);
    }
  }
  spaces::SaveFavorites(profile()->GetPrefs(),
                        all_favorites_);
  NotifyChanged();
  for (size_t i = 0;
       i < imported.source_ids.size() && i < targets.size(); ++i) {
    result.targets[imported.source_ids[i]] = targets[i];
  }
  return result;
}

size_t SpacesController::AddImportedBookmarks(
    const std::string& name,
    spaces::PinnedTree bookmarks,
    std::vector<spaces::SiteIcon> icons) {
  if (bookmarks.empty()) {
    return 0;
  }
  spaces::PinnedTree& tree = mutable_active_space().pinned;
  const spaces::PinnedTree whole = tree;
  auto folder =
      std::ranges::find_if(tree, [&](const spaces::PinnedEntry& e) {
        return e.is_folder() && e.title == name;
      });
  if (folder == tree.end()) {
    spaces::PinnedEntry entry = spaces::PinnedEntry::Folder(name);
    entry.expanded = false;
    tree.push_back(std::move(entry));
    folder = std::prev(tree.end());
  }
  const size_t added = MergePinned(folder->children, bookmarks, whole);
  if (folder->children.empty()) {
    tree.erase(folder);
  }
  SaveSpaces();
  StoreSiteIcons(std::move(icons));
  return added;
}

void SpacesController::StoreSiteIcons(std::vector<spaces::SiteIcon> icons) {
  favicon::FaviconService* service = FaviconServiceFactory::GetForProfile(
      profile(), ServiceAccessType::EXPLICIT_ACCESS);
  if (!service || icons.empty()) {
    return;
  }
  // Once all are stored, the rows and tiles look their icons up again.
  base::RepeatingClosure stored = base::BarrierClosure(
      icons.size(), base::BindOnce(&SpacesController::NotifyChanged,
                                   weak_factory_.GetWeakPtr()));
  for (const spaces::SiteIcon& icon : icons) {
    gfx::Image image = gfx::Image::CreateFrom1xPNGBytes(
        base::as_byte_span(icon.png));
    if (image.IsEmpty() || !icon.page_url.is_valid() ||
        !icon.icon_url.is_valid()) {
      stored.Run();
      continue;
    }
    service->SetOnDemandFavicons(
        icon.page_url, icon.icon_url, favicon_base::IconType::kFavicon, image,
        base::BindOnce([](base::RepeatingClosure stored,
                          bool) { stored.Run(); },
                       stored));
  }
}

bool SpacesController::CanGroupRows(tabs::TabInterface* onto_tab,
                                    const std::string& onto_entry,
                                    tabs::TabInterface* tab,
                                    const std::string& entry_id) const {
  const spaces::PinnedTree& tree = active_space().pinned;
  const bool dragged_pinned =
      !entry_id.empty() && spaces::FindEntry(tree, entry_id);
  const bool onto_pinned =
      !onto_entry.empty() && spaces::FindEntry(tree, onto_entry);
  auto groupable = [&](tabs::TabInterface* t) {
    return t && !IsFavoriteTab(t) && !t->GetSplit() &&
           t->GetContents()->GetLastCommittedURL().is_valid();
  };
  if (!(dragged_pinned || groupable(tab)) ||
      !(onto_pinned || groupable(onto_tab))) {
    return false;
  }
  return dragged_pinned ? entry_id != onto_entry : tab != onto_tab;
}

void SpacesController::GroupRows(tabs::TabInterface* onto_tab,
                                 const std::string& onto_entry,
                                 tabs::TabInterface* tab,
                                 const std::string& entry_id) {
  if (!CanGroupRows(onto_tab, onto_entry, tab, entry_id)) {
    return;
  }
  // Each save reloads the Spaces: the tree is looked up again every time.
  auto tree = [this]() -> spaces::PinnedTree& {
    return mutable_active_space().pinned;
  };
  const bool dragged_pinned =
      !entry_id.empty() && spaces::FindEntry(tree(), entry_id);
  // The target pinned first (an open today tab at the end of the root).
  std::string target = onto_entry;
  if (target.empty() || !spaces::FindEntry(tree(), target)) {
    PinTab(onto_tab, "");
    target =
        spaces::GetTabValue(onto_tab->GetHandle(), kPinnedKey).value_or("");
    if (!spaces::FindEntry(tree(), target)) {
      return;
    }
  }
  if (spaces::DepthOf(tree(), target) > 0) {
    // Already in a folder: the dragged one joins it, after the target.
    if (dragged_pinned) {
      MoveEntryNextTo(entry_id, target, /*after=*/true);
    } else {
      PinTabNextTo(tab, target, /*after=*/true);
    }
    return;
  }
  spaces::PinnedEntry folder =
      spaces::PinnedEntry::Folder(base::UTF16ToUTF8(Tr(u"Nouveau dossier")));
  folder.expanded = true;
  const std::string folder_id = folder.id;
  spaces::InsertEntry(tree(), std::move(folder), target, /*after=*/false);
  SaveSpaces();
  MoveEntry(target, folder_id);
  if (dragged_pinned) {
    MoveEntry(entry_id, folder_id);
  } else {
    PinTab(tab, folder_id);
  }
  // Its name, ready to type.
  entry_to_rename_ = folder_id;
  NotifyChanged();
}

std::string SpacesController::TakeEntryToRename() {
  return std::exchange(entry_to_rename_, std::string());
}

void SpacesController::RenameEntry(const std::string& entry_id,
                                   const std::string& title) {
  spaces::PinnedEntry* entry =
      spaces::FindEntry(mutable_active_space().pinned, entry_id);
  if (entry && !title.empty() && entry->title != title) {
    entry->title = title;
    entry->renamed = !entry->is_folder();
    SaveSpaces();
  }
}

bool SpacesController::IsAwayFromLink(tabs::TabInterface* tab,
                                      const std::string& entry_id) const {
  const spaces::PinnedEntry* entry =
      spaces::FindEntry(active_space().pinned, entry_id);
  content::NavigationEntry* page =
      tab ? tab->GetContents()->GetController().GetLastCommittedEntry()
          : nullptr;
  if (!entry || entry->is_folder() || !page || page->IsInitialEntry() ||
      !page->GetVirtualURL().is_valid() || IsHomeTab(tab)) {
    return false;
  }
  const GURL link(entry->url);
  if (spaces::IsSameLink(link, page->GetVirtualURL())) {
    return false;
  }
  // Where the link itself leads (a sign-in's return, "/" to "/home").
  return std::ranges::none_of(
      page->GetRedirectChain(),
      [&](const GURL& url) { return spaces::IsSameLink(link, url); });
}

void SpacesController::ReturnToLink(std::string entry_id) {
  const spaces::PinnedEntry* entry =
      spaces::FindEntry(active_space().pinned, entry_id);
  tabs::TabInterface* tab = SharedTabForEntry(entry_id);
  if (!entry || !tab) {
    return;
  }
  const GURL link(entry->url);
  ActivateTab(tab);
  tab->GetContents()->GetController().LoadURL(
      link, content::Referrer(), ui::PAGE_TRANSITION_AUTO_BOOKMARK,
      std::string());
}

void SpacesController::UpdateLink(const std::string& entry_id) {
  tabs::TabInterface* tab = SharedTabForEntry(entry_id);
  spaces::PinnedEntry* entry =
      spaces::FindEntry(mutable_active_space().pinned, entry_id);
  if (!entry || !tab) {
    return;
  }
  const GURL url = tab->GetContents()->GetLastCommittedURL();
  if (!url.is_valid() || url.is_empty()) {
    return;
  }
  entry->url = url.spec();
  if (!entry->renamed) {
    entry->title = base::UTF16ToUTF8(tab->GetContents()->GetTitle());
  }
  SaveSpaces();
}

void SpacesController::SetFolderHue(const std::string& folder_id,
                                   std::optional<int> hue) {
  spaces::PinnedEntry* folder =
      spaces::FindEntry(mutable_active_space().pinned, folder_id);
  if (folder && folder->is_folder() && folder->hue != hue) {
    folder->hue = hue;
    SaveSpaces();
  }
}

void SpacesController::ToggleFolder(const std::string& folder_id) {
  if (spaces::PinnedEntry* folder =
          spaces::FindEntry(mutable_active_space().pinned, folder_id)) {
    folder->expanded = !folder->expanded;
    SaveSpaces();
  }
}

void SpacesController::DeleteFolder(const std::string& folder_id) {
  // Its sites and subfolders take its place.
  if (spaces::DissolveFolder(mutable_active_space().pinned, folder_id)) {
    SaveSpaces();
  }
}

base::CallbackListSubscription SpacesController::RegisterOnChanged(
    base::RepeatingClosure cb) {
  return on_changed_.Add(std::move(cb));
}

namespace {

// The duplicate favorites removed in this run, with the one each joined:
// the tabs restored later (or in another window) follow.
std::map<std::string, std::string>& MergedFavorites() {
  static base::NoDestructor<std::map<std::string, std::string>> merged;
  return *merged;
}

}  // namespace

void SpacesController::OnTabStripModelChanged(
    TabStripModel* model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  switch (change.type()) {
    case TabStripModelChange::kInserted:
      for (const auto& inserted : change.GetInsert()->contents) {
        // Cookie walls accepted, or the card about it (cookie_consent.h).
        CookieConsent::CreateForWebContents(inserted.contents);
        // Protected videos Chromium can't play (webkit_offer.h).
        WebKitOffer::CreateForWebContents(inserted.contents);
        // The sites' look changed by the user (site_boost.h).
        SiteBoost::CreateForWebContents(inserted.contents);
        // A new Bro, opening the link it was invited with (invites.h).
        if (Invites* invites = Invites::ForProfile(profile())) {
          invites->WatchTab(inserted.contents);
        }
        // Restored from the session, moved from another window, or new.
        for (const auto& [key, value] :
             spaces::TakeRestoredData(inserted.contents)) {
          spaces::SetTabValue(inserted.tab->GetHandle(), key, value);
        }
        // Of a duplicate favorite removed: of the one kept.
        if (std::optional<std::string> favorite = spaces::GetTabValue(
                inserted.tab->GetHandle(), kFavoriteKey)) {
          if (auto it = MergedFavorites().find(*favorite);
              it != MergedFavorites().end()) {
            SetTabValue(inserted.tab, kFavoriteKey, it->second);
          }
        }
        std::optional<std::string> space =
            spaces::GetTabValue(inserted.tab->GetHandle(), kSpaceKey);
        SetTabValue(inserted.tab, kSpaceKey,
                    space && HasSpace(*space) ? *space
                                              : SpaceOfNewTab(inserted.contents));
        // Opened from a favorite's tab on its site (a YouTube video in a new
        // tab): it joins the favorite (the prototype's grouped videos), while
        // the favorite has room.
        tabs::TabInterface* opener = model_->GetOpenerOfTabAt(inserted.index);
        // Its place in today's list (every window's): one come from another
        // window keeps its own.
        TakePlace(inserted.tab);
        // A new tab is of no group (only "Ranger" groups): opened from a
        // grouped tab, it goes just before the groups; nothing else moves.
        if (!space) {
          base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
              FROM_HERE, base::BindOnce(&SpacesController::PlaceBeforeGroups,
                                        weak_factory_.GetWeakPtr(),
                                        inserted.tab->GetHandle()));
        }
        if (opener && !space && IsFavoriteTab(opener) &&
            !IsFavoriteTab(inserted.tab)) {
          base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
              FROM_HERE,
              base::BindOnce(&SpacesController::GroupWithOpener,
                             weak_factory_.GetWeakPtr(),
                             inserted.tab->GetHandle(), opener->GetHandle(),
                             /*tries=*/10));
        }
      }
      break;
    case TabStripModelChange::kMoved:
      // Moved by Chromium or Bro (a split made, a favorite's tab), not to
      // follow the list: the list follows it.
      if (!arranging_) {
        RePlace(change.GetMove()->tab);
      }
      break;
    case TabStripModelChange::kRemoved:
      for (const auto& removed : change.GetRemove()->contents) {
        freezing_votes_.erase(removed.tab->GetHandle());
        left_at_.erase(removed.tab->GetHandle());
        if (removed.remove_reason == TabRemovedReason::kDeleted) {
          seen_counts_.erase(removed.tab->GetHandle());
          news_tabs_.erase(removed.tab->GetHandle());
        }
        if (removed.remove_reason == TabRemovedReason::kDeleted) {
          spaces::ForgetTab(removed.tab->GetHandle());
          std::erase(SharedOrder(profile()), removed.tab->GetHandle());
          MemoryWatch::Get().TabsClosed();
        }
      }
      break;
    case TabStripModelChange::kReplaced: {
      // A discard swapped the WebContents: votes and session ids follow it.
      tabs::TabInterface* tab = change.GetReplace()->tab;
      freezing_votes_.erase(tab->GetHandle());
      CookieConsent::CreateForWebContents(tab->GetContents());
      WebKitOffer::CreateForWebContents(tab->GetContents());
      SiteBoost::CreateForWebContents(tab->GetContents());
      for (const auto& [key, value] :
           spaces::GetDataForContents(tab->GetContents())) {
        SetTabValue(tab, key, value);
      }
      break;
    }
    default:
      break;
  }

  // The tabs that were shown (with a split, both halves) are left now.
  if (selection.active_tab_changed() &&
      change.type() != TabStripModelChange::kRemoved && selection.old_tab) {
    const base::TimeTicks now = base::TimeTicks::Now();
    left_at_[selection.old_tab->GetHandle()] = now;
    for (tabs::TabInterface* half : SplitTabsOf(selection.old_tab)) {
      left_at_[half->GetHandle()] = now;
    }
  }

  // Picture-in-Picture follows the video when its tab is left (not closed).
  // Both halves of a split stay on screen: moving between them is not
  // leaving.
  if (selection.active_tab_changed() &&
      change.type() != TabStripModelChange::kRemoved) {
    tabs::TabInterface* old_tab = selection.old_tab;
    const bool within_split =
        old_tab && selection.new_tab && old_tab->GetSplit() &&
        old_tab->GetSplit() == selection.new_tab->GetSplit();
    if (!within_split) {
      OnActiveTabChanged(
          old_tab ? old_tab->GetContents() : nullptr,
          old_tab && StateOf(old_tab).audible,
          selection.new_tab ? selection.new_tab->GetContents() : nullptr);
    }
  }

  // The tab shown now (both halves of a split): its count is seen.
  if (selection.active_tab_changed() && selection.new_tab) {
    UpdateNews(selection.new_tab);
    for (tabs::TabInterface* half : SplitTabsOf(selection.new_tab)) {
      UpdateNews(half);
    }
    LoadSplitPages(selection.new_tab);
    // Posted: in the active window, Chromium wakes it up by itself.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&SpacesController::WakeShownPages,
                       weak_factory_.GetWeakPtr()));
  }

  // A Space's empty page goes once another tab shows.
  if (selection.active_tab_changed() && selection.old_tab &&
      selection.old_tab != selection.new_tab && IsHomeTab(selection.old_tab) &&
      model_->GetIndexOfTab(selection.old_tab) != TabStripModel::kNoTab) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpacesController> self, tabs::TabHandle handle) {
              tabs::TabInterface* tab = handle.Get();
              if (self && tab && self->IsHomeTab(tab) && !self->IsShown(tab)) {
                self->CloseTab(tab);
              }
            },
            weak_factory_.GetWeakPtr(), selection.old_tab->GetHandle()));
  }
  // A grouped favorite shows the tab last gone to.
  if (selection.active_tab_changed() && selection.new_tab &&
      IsFavoriteTab(selection.new_tab)) {
    favorite_shown_[*spaces::GetTabValue(selection.new_tab->GetHandle(),
                                         kFavoriteKey)] =
        selection.new_tab->GetHandle();
  }
  // A shared favorite belongs to every Space: going to it never switches
  // Space.
  if (selection.active_tab_changed() && selection.new_tab &&
      !IsSharedFavoriteTab(selection.new_tab)) {
    const std::string new_space = SpaceOf(selection.new_tab);
    if (new_space != active_space_id_) {
      tabs::TabInterface* stay = nullptr;
      if (change.type() == TabStripModelChange::kRemoved) {
        // Closing the active tab must not jump to another Space: prefer the
        // current Space's most recent tab, once the model is done notifying.
        stay = LastActiveTabOf(active_space_id_);
      }
      if (stay) {
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE,
            base::BindOnce(
                [](base::WeakPtr<SpacesController> self,
                   tabs::TabHandle handle) {
                  if (self && handle.Get()) {
                    self->ActivateTab(handle.Get());
                  }
                },
                weak_factory_.GetWeakPtr(), stay->GetHandle()));
      } else if (change.type() == TabStripModelChange::kRemoved) {
        // Its last tab closed: the Space stays, on its empty page.
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(&SpacesController::ShowSpaceHome,
                                      weak_factory_.GetWeakPtr()));
      } else {
        // The user went to a tab of another Space (shortcut, tab search, a
        // restored session): that Space becomes the active one.
        SetActiveSpace(new_space);
      }
    }
  }

  UpdateFreezingVotes();
  NotifyChanged();
}

void SpacesController::OnTabChangedAt(tabs::TabInterface* tab,
                                      TabChangeType change_type) {
  // A page opened from a Space's empty page: it becomes one of its tabs.
  if (IsHomeTab(tab) &&
      tab->GetContents()->GetController().GetEntryCount() > 1) {
    SetTabValue(tab, kHomeKey, "");
  }
  // A tab starting or stopping sound, wherever it is: favorites and the
  // other Spaces' pastilles show it.
  // Its title's count going up while it is not shown: a dot, wherever it
  // is (UpdateNews).
  const bool news_changed = UpdateNews(tab);
  const bool audible = StateOf(tab).audible;
  const bool was_audible = audible_tabs_.contains(tab->GetHandle());
  if (news_changed && audible == was_audible) {
    NotifyChanged();
    return;
  }
  if (audible != was_audible) {
    if (audible) {
      audible_tabs_.insert(tab->GetHandle());
    } else {
      audible_tabs_.erase(tab->GetHandle());
    }
    NotifyChanged();
    return;
  }
  if (SpaceOf(tab) == active_space_id_) {
    NotifyChanged();
  }
}

void SpacesController::LoadSplitPages(tabs::TabInterface* tab) {
  if (!tab || !IsActiveTab(tab)) {
    return;
  }
  // Chromium loads only the active page; a page not loaded yet (restored,
  // asleep) would stay empty beside it.
  for (tabs::TabInterface* page : SplitTabsOf(tab)) {
    page->GetContents()->GetController().LoadIfNecessary();
  }
}

void SpacesController::WakeShownPages() {
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (IsShown(tab) && StateOf(tab).sleeping) {
      content::NavigationController& controller =
          tab->GetContents()->GetController();
      controller.SetNeedsReload();
      controller.LoadIfNecessary();
    }
  }
}

void SpacesController::OnSplitTabChanged(const SplitTabChange& change) {
  switch (change.type) {
    case SplitTabChange::Type::kAdded: {
      const split_tabs::SplitTabVisualData& visual_data =
          change.GetAddedChange()->visual_data();
      split_layouts_[change.split_id] = visual_data;
      std::vector<tabs::TabInterface*> pages;
      for (const auto& [tab, index] : change.GetAddedChange()->tabs()) {
        pages.push_back(tab);
      }
      // Shown: all its pages load. Posted: Chromium is notifying.
      for (tabs::TabInterface* page : pages) {
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(
                           [](base::WeakPtr<SpacesController> self,
                              tabs::TabHandle page) {
                             if (self && page.Get()) {
                               self->LoadSplitPages(page.Get());
                             }
                           },
                           weak_factory_.GetWeakPtr(), page->GetHandle()));
      }
      if (pages.size() < 3) {
        break;
      }
      if (PageCount(visual_data.bro_grid()) == pages.size()) {
        SaveSplitGrid(pages, visual_data);
      } else if (std::optional<SplitGrid> saved = ParseGrid(
                     spaces::GetTabValue(pages.front()->GetHandle(),
                                         spaces::kSplitGridKey)
                         .value_or(""));
                 saved && PageCount(*saved) == pages.size()) {
        // Restored without its layout. Posted: Chromium is notifying.
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(&SpacesController::RestoreSplitGrid,
                                      weak_factory_.GetWeakPtr(),
                                      change.split_id, *saved));
      }
      break;
    }
    case SplitTabChange::Type::kVisualsChanged:
      split_layouts_[change.split_id] =
          change.GetVisualsChange()->new_visual_data();
      if (!change.GetVisualsChange()->is_intermediate() &&
          model_->ContainsSplit(change.split_id)) {
        SaveSplitGrid(model_->GetSplitData(change.split_id)->ListTabs(),
                      change.GetVisualsChange()->new_visual_data());
      }
      break;
    case SplitTabChange::Type::kContentsChanged:
      break;
    case SplitTabChange::Type::kRemoved: {
      // Chromium ends a split when one of its pages is closed: one of 3 or
      // 4 goes on with the others (once Chromium is done removing).
      const SplitTabChange::RemovedChange* removed =
          change.GetRemovedChange();
      auto layout = split_layouts_.find(change.split_id);
      if (layout != split_layouts_.end() && removed->tabs().size() > 2 &&
          removed->reason() !=
              SplitTabChange::SplitTabRemoveReason::kSplitTabUpdated) {
        std::vector<tabs::TabHandle> pages;
        for (const auto& [tab, index] : removed->tabs()) {
          pages.push_back(tab->GetHandle());
        }
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(&SpacesController::ResplitRemaining,
                                      weak_factory_.GetWeakPtr(),
                                      std::move(pages), layout->second));
      }
      if (layout != split_layouts_.end()) {
        split_layouts_.erase(layout);
      }
      break;
    }
  }
  NotifyChanged();
}

void SpacesController::SaveActiveSpace() {
  // In the session, as the window's: shown again when Bro opens it again
  // (OnWindowRestored).
  spaces::SetWindowValue(browser_->GetSessionID().id(), kSpaceKey,
                         active_space_id_);
  if (SessionService* session =
          SessionServiceFactory::GetForProfile(profile())) {
    session->AddWindowExtraData(browser_->GetSessionID(), kSpaceKey,
                                active_space_id_);
  }
}

void SpacesController::OnWindowRestored(int32_t window_id,
                                        const spaces::TabData& data) {
  if (window_id != browser_->GetSessionID().id()) {
    return;
  }
  const auto it = data.find(kSpaceKey);
  if (it == data.end() || !HasSpace(it->second) ||
      it->second == active_space_id_) {
    return;
  }
  // The Space the window showed when Bro quit (its tabs may all be in
  // another one: a shared favorite was shown, or it had none).
  tabs::TabInterface* active = model_->GetActiveTab();
  if (active && IsSharedFavoriteTab(active)) {
    SetActiveSpace(it->second);
  } else {
    ActivateSpace(it->second);
  }
}

void SpacesController::OnTabDataChanged(tabs::TabHandle tab) {
  if (tabs::TabInterface* interface = tab.Get();
      interface && model_->GetIndexOfTab(interface) != TabStripModel::kNoTab) {
    UpdateFreezingVotes();
    NotifyChanged();
  }
}

std::vector<tabs::TabInterface*> SpacesController::NavigableTabs() {
  std::vector<tabs::TabInterface*> tabs;
  for (const spaces::Favorite& favorite : favorites_) {
    if (tabs::TabInterface* tab = TabForFavorite(favorite.id)) {
      tabs.push_back(tab);
    }
  }
  auto add_entry = [&](const spaces::PinnedEntry& entry) {
    if (tabs::TabInterface* tab = TabForEntry(entry.id)) {
      tabs.push_back(tab);
    }
  };
  for (const spaces::PinnedEntry& entry : active_space().pinned) {
    if (entry.is_folder()) {
      std::ranges::for_each(entry.children, add_entry);
    } else {
      add_entry(entry);
    }
  }
  std::ranges::copy(TodayTabs(), std::back_inserter(tabs));
  return tabs;
}

void SpacesController::OnLifecycleUnitStateChanged(
    resource_coordinator::LifecycleUnit* lifecycle_unit,
    resource_coordinator::LifecycleUnitState last_state) {
  // Rows show frozen and sleeping tabs differently.
  auto* external = lifecycle_unit->AsTabLifecycleUnitExternal();
  content::WebContents* contents =
      external ? external->GetWebContents() : nullptr;
  if (contents && model_->GetIndexOfWebContents(contents) !=
                      TabStripModel::kNoTab) {
    NotifyChanged();
  }
}

void SpacesController::OnMemoryShort(bool critical) {
  PutIdleTabsToSleep(/*force=*/false,
                     critical ? kSleepAfterCritical : kSleepAfterShort);
}

void SpacesController::OnRunawayPage(content::WebContents* contents) {
  const int index = model_->GetIndexOfWebContents(contents);
  if (index == TabStripModel::kNoTab || !browser_->IsActive() ||
      DefaultBrowserCard::IsShowing()) {
    return;
  }
  tabs::TabInterface* tab = model_->GetTabAtIndex(index);
  // Freezing stops most of them after 5 min: those left are kept awake by
  // what they may do (notifications, a lock on their data…). Not what the
  // user follows from afar.
  const TabState state = StateOf(tab);
  if (IsShown(tab) || state.audible || state.sleeping || state.frozen ||
      tab->GetHandle() == media_tab_ || mcp::IsPageDriven(contents) ||
      IdleTime(tab, base::TimeTicks::Now()) <
          TestIdleTimes().freeze.value_or(kFreezeAfter + base::Minutes(1))) {
    return;
  }
  if (!runaway_pages_told_
           .emplace(tab->GetHandle(),
                    contents->GetLastCommittedURL().GetWithEmptyPath())
           .second) {
    return;
  }
  DefaultBrowserCard::Show(
      browser_, base::DoNothing(), DefaultBrowserCard::Kind::kBusyPage,
      base::BindOnce(
          [](base::WeakPtr<SpacesController> self, tabs::TabHandle handle) {
            tabs::TabInterface* tab = handle.Get();
            if (!self || !tab || self->IsShown(tab)) {
              return;
            }
            if (auto* lifecycle = resource_coordinator::
                    TabLifecycleUnitExternal::FromWebContents(
                        tab->GetContents())) {
              lifecycle->DiscardTab(
                  ::mojom::LifecycleUnitDiscardReason::EXTERNAL);
            }
          },
          weak_factory_.GetWeakPtr(), tab->GetHandle()),
      Tr(u"« $1 » occupe le processeur depuis plusieurs minutes alors que "
         u"vous ne la regardez pas. En sommeil, elle s’arrête et se recharge "
         u"quand vous y revenez.",
         {gfx::TruncateString(contents->GetTitle(), 40, gfx::WORD_BREAK)}));
}

void SpacesController::OnPagesMeasured() {
  const base::TimeTicks now = base::TimeTicks::Now();
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    auto* usage = TabResourceUsageTabHelper::From(tab);
    const int64_t bytes =
        usage ? static_cast<int64_t>(usage->GetMemoryUsage().InBytes()) : 0;
    if (bytes < MemoryWatch::HeavyPageBytes()) {
      continue;
    }
    content::WebContents* contents = tab->GetContents();
    if (!IsShown(tab)) {
      // In the background, it sleeps as soon as it would freeze.
      if (IsInactiveForSleep(tab) &&
          IdleTime(tab, now) >= TestIdleTimes().freeze.value_or(kFreezeAfter)) {
        if (auto* lifecycle = resource_coordinator::TabLifecycleUnitExternal::
                FromWebContents(contents)) {
          lifecycle->DiscardTab(::mojom::LifecycleUnitDiscardReason::EXTERNAL);
        }
      }
      continue;
    }
    const std::pair<tabs::TabHandle, GURL> page(
        tab->GetHandle(), contents->GetLastCommittedURL().GetWithEmptyPath());
    if (tab != ActiveTab() || page == heavy_page_told_ ||
        !browser_->IsActive() || DefaultBrowserCard::IsShowing()) {
      continue;
    }
    heavy_page_told_ = page;
    DefaultBrowserCard::Show(
        browser_, base::DoNothing(), DefaultBrowserCard::Kind::kHeavyPage,
        base::BindOnce(
            [](base::WeakPtr<content::WebContents> contents) {
              if (contents) {
                contents->GetController().Reload(content::ReloadType::NORMAL,
                                                 /*check_for_repost=*/true);
              }
            },
            contents->GetWeakPtr()),
        Tr(u"« $1 » occupe $2. La recharger libère cette mémoire ; "
           u"enregistrez d’abord ce que vous y écrivez.",
           {gfx::TruncateString(contents->GetTitle(), 40, gfx::WORD_BREAK),
            FormatMemory(bytes)}));
  }
}

void SpacesController::PutIdleTabsToSleep(bool force, base::TimeDelta after) {
  const base::TimeTicks now = base::TimeTicks::Now();
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (IsShown(tab) || IsGridFavoriteTab(tab) || WaitsForNews(tab) ||
        tab->GetHandle() == media_tab_ ||
        mcp::IsPageDriven(tab->GetContents())) {
      continue;
    }
    content::WebContents* contents = tab->GetContents();
    const TabState state = StateOf(tab);
    const bool idle = IdleTime(tab, now) >= TestIdleTimes().sleep.value_or(after);
    const bool background_space = SpaceOf(tab) != active_space_id_;
    if (state.sleeping || state.audible ||
        !(idle || (force && background_space)) || !MaySleep(tab)) {
      continue;
    }
    if (auto* lifecycle =
            resource_coordinator::TabLifecycleUnitExternal::FromWebContents(
                contents)) {
      // EXTERNAL discards are never refused: MaySleep() checked Chromium's
      // rules first.
      lifecycle->DiscardTab(
          ::mojom::LifecycleUnitDiscardReason::EXTERNAL);
    }
  }
}

bool SpacesController::IsInactiveForSleep(tabs::TabInterface* tab) const {
  if (IsShown(tab) || IsGridFavoriteTab(tab) || WaitsForNews(tab) ||
      tab->GetHandle() == media_tab_ ||
      mcp::IsPageDriven(tab->GetContents())) {
    return false;
  }
  const TabState state = StateOf(tab);
  return !state.sleeping && !state.audible && MaySleep(tab);
}

bool SpacesController::MaySleep(tabs::TabInterface* tab) const {
  if (!performance_manager::PerformanceManager::IsAvailable()) {
    return false;
  }
  auto* policy =
      performance_manager::policies::DiscardEligibilityPolicy::GetFromGraph(
          performance_manager::PerformanceManager::GetGraph());
  base::WeakPtr<performance_manager::PageNode> page =
      performance_manager::PerformanceManager::
          GetPrimaryPageNodeForWebContents(tab->GetContents());
  return policy && page &&
         policy->CanDiscard(page.get(),
                            ::mojom::LifecycleUnitDiscardReason::PROACTIVE,
                            /*ignore_recent_visibility=*/true) ==
             performance_manager::policies::CanDiscardResult::kEligible;
}

void SpacesController::SleepInactiveTabs() {
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (!IsInactiveForSleep(tab)) {
      continue;
    }
    if (auto* lifecycle =
            resource_coordinator::TabLifecycleUnitExternal::FromWebContents(
                tab->GetContents())) {
      lifecycle->DiscardTab(::mojom::LifecycleUnitDiscardReason::EXTERNAL);
    }
  }
}

int64_t SpacesController::InactiveTabsMemory() const {
  int64_t bytes = 0;
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (IsInactiveForSleep(tab)) {
      if (auto* usage = TabResourceUsageTabHelper::From(tab)) {
        bytes += static_cast<int64_t>(usage->GetMemoryUsage().InBytes());
      }
    }
  }
  return bytes;
}

base::TimeDelta SpacesController::ArchiveAfter() {
  const base::CommandLine* command_line =
      base::CommandLine::ForCurrentProcess();
  int seconds = 0;
  if (base::StringToInt(
          command_line->GetSwitchValueASCII("bro-archive-after-seconds"),
          &seconds) &&
      seconds > 0) {
    return base::Seconds(seconds);
  }
  return base::Hours(ArchiveAfterHours());
}

void SpacesController::ArchiveIdleTabs() {
  const base::TimeDelta after = ArchiveAfter();
  if (!after.is_positive()) {
    return;
  }
  const base::TimeTicks now = base::TimeTicks::Now();
  std::vector<tabs::TabInterface*> idle;
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (IsShown(tab) || IsFavoriteTab(tab) || IsHomeTab(tab) ||
        tab->IsSplit() || IdleTime(tab, now) < after ||
        StateOf(tab).audible) {
      continue;
    }
    // Only "Aujourd'hui": a tab linked to one of its Space's pinned sites
    // stays (it goes back to being a greyed pinned site when closed).
    const std::string space_id = SpaceOf(tab);
    auto space = std::ranges::find(spaces_, space_id, &spaces::Space::id);
    const std::optional<std::string> entry =
        spaces::GetTabValue(tab->GetHandle(), kPinnedKey);
    if (space != spaces_.end() && entry &&
        spaces::FindEntry(space->pinned, *entry)) {
      continue;
    }
    idle.push_back(tab);
  }
  // Never the window's last tab.
  if (!idle.empty() && static_cast<int>(idle.size()) >= model_->count()) {
    idle.pop_back();
  }
  // Asleep first (most already are, after kSleepAfter): Chromium refuses
  // tabs it must keep (a form being filled, a capture...), and a sleeping
  // tab closes without running the page's unload handlers or asking.
  std::erase_if(idle, [&](tabs::TabInterface* tab) {
    if (StateOf(tab).sleeping) {
      return false;
    }
    auto* lifecycle =
        resource_coordinator::TabLifecycleUnitExternal::FromWebContents(
            tab->GetContents());
    return !lifecycle || !lifecycle->DiscardTab(
                             ::mojom::LifecycleUnitDiscardReason::EXTERNAL);
  });
  if (idle.empty()) {
    return;
  }
  std::vector<spaces::ArchivedTab> archived;
  const base::Time time = base::Time::Now();
  for (tabs::TabInterface* tab : idle) {
    content::WebContents* contents = tab->GetContents();
    const GURL url = contents->GetLastCommittedURL().is_valid()
                         ? contents->GetLastCommittedURL()
                         : contents->GetVisibleURL();
    if (url.is_valid() && !url.is_empty()) {
      archived.push_back({url.spec(), base::UTF16ToUTF8(contents->GetTitle()),
                          SpaceOf(tab), time});
    }
  }
  spaces::AddToArchive(profile()->GetPrefs(), archived);
  for (tabs::TabInterface* tab : idle) {
    CloseTab(tab);
  }
}

int SpacesController::ArchiveAfterHours() {
  return std::max(
      0, profile()->GetPrefs()->GetInteger(spaces::kArchiveAfterHoursPref));
}

void SpacesController::SetArchiveAfterHours(int hours) {
  profile()->GetPrefs()->SetInteger(spaces::kArchiveAfterHoursPref,
                                    std::max(0, hours));
}

std::vector<spaces::ArchivedTab> SpacesController::ArchivedTabs() {
  return spaces::LoadArchive(profile()->GetPrefs());
}

std::vector<spaces::ArchivedTab> SpacesController::ActiveSpaceArchive() {
  std::vector<spaces::ArchivedTab> tabs = ArchivedTabs();
  // Tabs of a Space since deleted show in the first one.
  const bool first = active_space_id_ == spaces_.front().id;
  std::erase_if(tabs, [&](const spaces::ArchivedTab& tab) {
    return tab.space_id != active_space_id_ &&
           !(first && !HasSpace(tab.space_id));
  });
  return tabs;
}

void SpacesController::ClearActiveSpaceArchive() {
  spaces::ClearArchive(profile()->GetPrefs(), active_space_id_);
}

void SpacesController::ForgetSite(const GURL& url) {
  const std::string domain = ForgetSiteDomain(url);
  if (domain.empty()) {
    return;
  }
  auto of_site = [&domain](const GURL& page) {
    return page.host() == domain || page.DomainIs(domain);
  };
  // Its tabs close first, in every window (as Brave's Shred): nothing of the
  // site loads again meanwhile; pinned sites and favorites keep their place.
  for (SpacesController* window : ForProfile(profile())) {
    std::vector<tabs::TabInterface*> closing;
    for (const auto& [tab, space] : window->AllTabs()) {
      if (of_site(tab->GetContents()->GetLastCommittedURL()) ||
          of_site(tab->GetContents()->GetVisibleURL())) {
        closing.push_back(tab);
      }
    }
    for (tabs::TabInterface* tab : closing) {
      window->CloseTab(tab);
    }
  }
  PrefService* prefs = profile()->GetPrefs();
  for (const spaces::ArchivedTab& tab : spaces::LoadArchive(prefs)) {
    if (of_site(GURL(tab.url))) {
      spaces::RemoveFromArchive(prefs, tab.url, tab.archived);
    }
  }
  // In every profile of the Spaces.
  std::set<Profile*> others;
  for (const spaces::Space& space : spaces_) {
    if (Profile* other = profiles::Find(profile(), space.profile);
        other && other != profile()) {
      others.insert(other);
    }
  }
  for (Profile* other : others) {
    bro::ForgetSite(other, domain, {}, base::DoNothing());
  }
  bro::ForgetSite(profile(), domain, {},
                  base::BindOnce(
                      [](std::string domain) {
                        VLOG(1) << "Bro: " << domain << " oublié";
                      },
                      domain));
}

void SpacesController::RestoreArchived(const spaces::ArchivedTab& tab) {
  spaces::RemoveFromArchive(profile()->GetPrefs(), tab.url, tab.archived);
  // In the Space shown, whichever it was archived from: reopening a page
  // never switches Space.
  content::WebContents* contents = chrome::AddSelectedTabWithURL(
      browser_, GURL(tab.url), ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  tabs::TabInterface* restored =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  if (restored) {
    SetTabValue(restored, kSpaceKey, active_space_id_);
  }
}

void SpacesController::RenameSyncedIds(
    const std::map<std::string, std::string>& ids) {
  auto renamed = [&](const std::string& id) {
    auto it = ids.find(id);
    return it == ids.end() ? id : it->second;
  };
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    for (const char* key : {kSpaceKey, kPinnedKey, kFavoriteKey}) {
      std::optional<std::string> value =
          spaces::GetTabValue(tab->GetHandle(), key);
      if (value && renamed(*value) != *value) {
        SetTabValue(tab, key, renamed(*value));
      }
    }
  }
  active_space_id_ = renamed(active_space_id_);
}

void SpacesController::DropStaleTabIds() {
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    std::optional<std::string> entry =
        spaces::GetTabValue(tab->GetHandle(), kPinnedKey);
    if (entry && std::ranges::none_of(spaces_, [&](const spaces::Space& s) {
          return spaces::FindEntry(s.pinned, *entry);
        })) {
      SetTabValue(tab, kPinnedKey, "");
    }
    std::optional<std::string> favorite =
        spaces::GetTabValue(tab->GetHandle(), kFavoriteKey);
    if (favorite &&
        std::ranges::none_of(all_favorites_, [&](const spaces::Favorite& f) {
          return f.id == *favorite;
        })) {
      // As RemoveFavorite: a today tab of the shown Space.
      SetTabValue(tab, kFavoriteKey, "");
      SetTabValue(tab, kSpaceKey, active_space_id_);
    }
  }
  NotifyChanged();
}

std::string SpacesController::SpaceOf(const tabs::TabInterface* tab) const {
  return spaces::GetTabValue(tab->GetHandle(), kSpaceKey)
      .value_or(active_space_id_);
}

bool SpacesController::HasSpace(const std::string& space_id) const {
  return std::ranges::any_of(
      spaces_, [&](const spaces::Space& s) { return s.id == space_id; });
}

void SpacesController::SetTabValue(tabs::TabInterface* tab,
                                   const std::string& key,
                                   const std::string& value) {
  spaces::SetTabValue(tab->GetHandle(), key, value);
  // A tab that changed Space, or joined or left a favorite: in the right
  // profile (once the other values it gets with it are set).
  if (key == kSpaceKey || key == kFavoriteKey) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SpacesController::EnsureProfile,
                                  weak_factory_.GetWeakPtr(), tab->GetHandle()));
  }
  // Persist it now; SessionService re-adds it on rebuilds (patch 0012).
  if (SessionService* session =
          SessionServiceFactory::GetForProfile(profile())) {
    session->AddTabExtraData(
        browser_->GetSessionID(),
        sessions::SessionTabHelper::IdForTab(tab->GetContents()), key.c_str(),
        value);
  }
}

tabs::TabInterface* SpacesController::LastActiveTabOf(
    const std::string& space_id) const {
  tabs::TabInterface* best = nullptr;
  base::TimeTicks best_time;
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (SpaceOf(tab) != space_id || IsHomeTab(tab)) {
      continue;
    }
    const base::TimeTicks time = tab->GetContents()->GetLastActiveTimeTicks();
    if (!best || time > best_time) {
      best = tab;
      best_time = time;
    }
  }
  return best;
}

void SpacesController::SetActiveSpace(const std::string& space_id) {
  active_space_id_ = space_id;
  SaveActiveSpace();
  UpdateGridFavorites();
  UpdateFreezingVotes();
  NotifyChanged();
}

void SpacesController::SaveSpaces() {
  // Other windows pick the change up through the pref observer.
  spaces::SaveSpaces(profile()->GetPrefs(), spaces_);
  NotifyChanged();
}

bool SpacesController::IsShown(tabs::TabInterface* tab) const {
  tabs::TabInterface* active = model_->GetActiveTab();
  return tab == active ||
         (active && tab->GetSplit() && tab->GetSplit() == active->GetSplit());
}

base::TimeDelta SpacesController::IdleTime(tabs::TabInterface* tab,
                                           base::TimeTicks now) const {
  base::TimeTicks since = tab->GetContents()->GetLastActiveTimeTicks();
  if (auto it = left_at_.find(tab->GetHandle()); it != left_at_.end()) {
    since = std::max(since, it->second);
  }
  return now - since;
}

void SpacesController::SetMediaTab(std::optional<tabs::TabHandle> tab) {
  if (tab == media_tab_) {
    return;
  }
  media_tab_ = tab;
  UpdateFreezingVotes();
}

bool SpacesController::WaitsForNews(tabs::TabInterface* tab) const {
  return (spaces::GetTabValue(tab->GetHandle(), spaces::kPinnedKey) ||
          IsFavoriteTab(tab)) &&
         spaces::NotificationCount(tab->GetContents()->GetTitle()) > 0;
}

void SpacesController::UpdateFreezingVotes() {
  const base::TimeTicks now = base::TimeTicks::Now();
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    const bool freeze =
        !IsShown(tab) && !IsGridFavoriteTab(tab) && !WaitsForNews(tab) &&
        tab->GetHandle() != media_tab_ &&
        !mcp::IsPageDriven(tab->GetContents()) &&
        (SpaceOf(tab) != active_space_id_ ||
         IdleTime(tab, now) >= TestIdleTimes().freeze.value_or(
                                   focus::Session::Get().IsFocusing()
                                       ? kFreezeAfterInFocus
                                       : kFreezeAfter));
    const tabs::TabHandle handle = tab->GetHandle();
    if (freeze && !freezing_votes_.contains(handle)) {
      freezing_votes_[handle] =
          std::make_unique<performance_manager::freezing::FreezingVote>(
              tab->GetContents());
    } else if (!freeze) {
      freezing_votes_.erase(handle);
    }
  }
}

void SpacesController::OnSpacesPrefChanged() {
  const std::vector<FavoriteTab> favorite_tabs = OpenFavoriteTabs();
  spaces_ = spaces::LoadSpaces(profile()->GetPrefs());
  // A Space's own engine (another device's sync, an import): Bro's (posted:
  // it saves the Spaces again).
  if (std::ranges::any_of(spaces_, [](const spaces::Space& space) {
        return !space.search.empty();
      })) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SpacesController::AdoptSpaceSearch,
                                  weak_factory_.GetWeakPtr()));
  }
  if (!HasSpace(active_space_id_)) {
    SetActiveSpace(spaces_.front().id);
  }
  // A Space that chose its own favorites or the shared ones (here or in
  // another window).
  UpdateGridFavorites();
  RelinkFavoriteTabs(favorite_tabs);
  // A profile chosen on another Mac: its tabs open again in it once loaded.
  for (const spaces::Space& space : spaces_) {
    if (!profile()->IsOffTheRecord() &&
        !profiles::Find(profile(), space.profile)) {
      profiles::Load(profile(), space.profile,
                     base::BindOnce(
                         [](base::WeakPtr<SpacesController> self, Profile*) {
                           if (self) {
                             self->EnsureProfiles();
                           }
                         },
                         weak_factory_.GetWeakPtr()));
    }
  }
  // A Space deleted from another window: its tabs here go to the active one.
  // A Space now of another profile: its tabs here open again in it.
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (!IsSharedFavoriteTab(tab) && !HasSpace(SpaceOf(tab))) {
      SetTabValue(tab, kSpaceKey, active_space_id_);
    } else {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&SpacesController::EnsureProfile,
                         weak_factory_.GetWeakPtr(), tab->GetHandle()));
    }
  }
  NotifyChanged();
}

void SpacesController::OnFavoritesPrefChanged() {
  all_favorites_ = spaces::LoadFavorites(profile()->GetPrefs());
  MergeDuplicateFavorites();
  UpdateGridFavorites();
  NotifyChanged();
}

void SpacesController::MergeDuplicateFavorites() {
  const std::map<std::string, std::string> removed =
      spaces::RemoveDuplicateFavorites(all_favorites_);
  if (removed.empty()) {
    return;
  }
  MergedFavorites().insert(removed.begin(), removed.end());
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    std::optional<std::string> favorite =
        spaces::GetTabValue(tab->GetHandle(), kFavoriteKey);
    if (auto it = favorite ? removed.find(*favorite) : removed.end();
        it != removed.end()) {
      SetTabValue(tab, kFavoriteKey, it->second);
    }
  }
  // The sync then deletes them on the other devices.
  spaces::SaveFavorites(profile()->GetPrefs(), all_favorites_);
}

void SpacesController::SetOwnFavorites(const std::string& space_id,
                                       bool own) {
  auto it = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  if (it == spaces_.end() || it->own_favorites == own) {
    return;
  }
  PrefService* prefs = profile()->GetPrefs();
  // None of its own yet: it starts with the shared ones.
  if (own && !std::ranges::contains(all_favorites_, space_id,
                                    &spaces::Favorite::space_id)) {
    std::vector<spaces::Favorite> copies;
    for (const spaces::Favorite& shared : all_favorites_) {
      if (shared.space_id == spaces::SharedFavoritesOf(it->profile)) {
        spaces::Favorite copy = spaces::MakeFavorite(shared.title, shared.url);
        copy.size = shared.size;
        copy.space_id = space_id;
        copies.push_back(std::move(copy));
      }
    }
    if (!copies.empty()) {
      std::ranges::move(copies, std::back_inserter(all_favorites_));
      spaces::SaveFavorites(prefs, all_favorites_);
    }
  }
  // Saved before it changes here: every window, this one too, moves its
  // favorites' tabs (OnSpacesPrefChanged).
  std::vector<spaces::Space> spaces = spaces_;
  spaces[it - spaces_.begin()].own_favorites = own;
  spaces::SaveSpaces(prefs, spaces);
}

void SpacesController::UseFavoritesEverywhere(const std::string& space_id) {
  if (!HasSpace(space_id)) {
    return;
  }
  const std::string scope = FavoriteScope(space_id);
  const std::vector<FavoriteTab> open = OpenFavoriteTabs();
  // The new shared list: this Space's, as they are (their ids too: their
  // open tabs stay theirs). The other profiles keep theirs.
  const std::string profile_id =
      std::ranges::find(spaces_, space_id, &spaces::Space::id)->profile;
  const std::string everywhere = spaces::SharedFavoritesOf(profile_id);
  auto of_profile = [&](const std::string& list) {
    return list == everywhere ||
           std::ranges::any_of(spaces_, [&](const spaces::Space& space) {
             return space.id == list && space.profile == profile_id;
           });
  };
  std::vector<spaces::Favorite> kept;
  for (const spaces::Favorite& favorite : all_favorites_) {
    if (favorite.space_id == scope) {
      spaces::Favorite shared = favorite;
      shared.space_id = everywhere;
      kept.push_back(std::move(shared));
    } else if (!of_profile(favorite.space_id)) {
      kept.push_back(favorite);
    }
  }
  // The tabs of the favorites deleted: relinked below, by their site.
  for (const FavoriteTab& open_tab : open) {
    std::optional<std::string> id =
        spaces::GetTabValue(open_tab.tab->GetHandle(), kFavoriteKey);
    if (id && !std::ranges::contains(kept, *id, &spaces::Favorite::id)) {
      SetTabValue(open_tab.tab, kFavoriteKey, "");
    }
  }
  all_favorites_ = std::move(kept);
  favorite_shown_.clear();
  PrefService* prefs = profile()->GetPrefs();
  spaces::SaveFavorites(prefs, all_favorites_);
  std::vector<spaces::Space> spaces = spaces_;
  for (spaces::Space& space : spaces) {
    if (space.profile == profile_id) {
      space.own_favorites = false;
    }
  }
  // Every window, this one too, moves its favorites' tabs
  // (OnSpacesPrefChanged).
  spaces::SaveSpaces(prefs, spaces);
  RelinkFavoriteTabs(open);
  UpdateGridFavorites();
  NotifyChanged();
}

std::vector<std::string> SpacesController::SpacesWithOtherFavorites(
    const std::string& space_id) const {
  const std::string scope = FavoriteScope(space_id);
  auto urls_of = [&](const std::string& list) {
    std::vector<std::string> urls;
    for (const spaces::Favorite& favorite : all_favorites_) {
      if (favorite.space_id == list) {
        urls.push_back(favorite.url);
      }
    }
    return urls;
  };
  const std::vector<std::string> mine = urls_of(scope);
  auto it = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  const std::string profile_id =
      it == spaces_.end() ? std::string() : it->profile;
  std::vector<std::string> names;
  for (const spaces::Space& space : spaces_) {
    if (space.id == space_id || space.profile != profile_id) {
      continue;
    }
    const std::vector<std::string> theirs = urls_of(FavoriteScope(space.id));
    if (!theirs.empty() && theirs != mine) {
      names.push_back(space.name);
    }
  }
  return names;
}

std::string SpacesController::FavoriteScope(
    const std::string& space_id) const {
  auto it = std::ranges::find(spaces_, space_id, &spaces::Space::id);
  if (it == spaces_.end()) {
    return std::string();
  }
  return it->own_favorites ? space_id : spaces::SharedFavoritesOf(it->profile);
}

bool SpacesController::IsShownFavoriteList(const std::string& scope) const {
  return std::ranges::any_of(spaces_, [&](const spaces::Space& space) {
    return FavoriteScope(space.id) == scope;
  });
}

std::vector<SpacesController::FavoriteTab> SpacesController::OpenFavoriteTabs()
    const {
  std::vector<FavoriteTab> open;
  for (int i = 0; i < model_->count(); ++i) {
    tabs::TabInterface* tab = model_->GetTabAtIndex(i);
    if (const spaces::Favorite* favorite = FavoriteOf(tab)) {
      open.push_back({tab, favorite->url, !HasSpace(favorite->space_id)});
    }
  }
  return open;
}

void SpacesController::RelinkFavoriteTabs(
    const std::vector<FavoriteTab>& open) {
  bool relinked = false;
  for (const FavoriteTab& open_tab : open) {
    tabs::TabInterface* tab = open_tab.tab;
    if (model_->GetIndexOfTab(tab) == TabStripModel::kNoTab ||
        FavoriteOf(tab)) {
      continue;  // Its list is still shown.
    }
    const std::string space = open_tab.shared || !HasSpace(SpaceOf(tab))
                                  ? active_space_id_
                                  : SpaceOf(tab);
    const std::string scope = FavoriteScope(space);
    auto favorite =
        std::ranges::find_if(all_favorites_, [&](const spaces::Favorite& f) {
          return f.space_id == scope && f.url == open_tab.url;
        });
    std::string favorite_id;
    if (favorite != all_favorites_.end()) {
      favorite_id = favorite->id;
    }
    SetTabValue(tab, kSpaceKey, space);
    SetTabValue(tab, kFavoriteKey, favorite_id);
    relinked = true;
  }
  if (relinked) {
    favorite_shown_.clear();
    UpdateFreezingVotes();
  }
}

void SpacesController::UpdateGridFavorites() {
  const std::string scope = FavoriteScope(active_space_id_);
  favorites_.clear();
  std::ranges::copy_if(all_favorites_, std::back_inserter(favorites_),
                       [&](const spaces::Favorite& f) {
                         return f.space_id == scope;
                       });
}

void SpacesController::SaveFavorites() {
  const std::string scope = FavoriteScope(active_space_id_);
  std::erase_if(all_favorites_, [&](const spaces::Favorite& f) {
    return f.space_id == scope;
  });
  for (spaces::Favorite& favorite : favorites_) {
    favorite.space_id = scope;
    all_favorites_.push_back(favorite);
  }
  spaces::SaveFavorites(profile()->GetPrefs(), all_favorites_);
}

base::OnceClosure SpacesController::SiteIconReadyCallback() {
  // Several icons often arrive together (and each row asks): one refresh.
  return base::BindOnce(
      [](base::WeakPtr<SpacesController> c) {
        if (!c || c->site_icon_refresh_pending_) {
          return;
        }
        c->site_icon_refresh_pending_ = true;
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(
                           [](base::WeakPtr<SpacesController> c) {
                             if (c) {
                               c->site_icon_refresh_pending_ = false;
                               c->NotifyChanged();
                             }
                           },
                           c));
      },
      weak_factory_.GetWeakPtr());
}

void SpacesController::NotifyChanged() {
  // This window's tabs may have changed: for the other devices.
  if (sync::BroSyncService* sync = sync::BroSyncService::ForProfile(profile())) {
    sync->TabsChanged();
  }
  on_changed_.Notify();
  // The other windows list this one's tabs too.
  for (SpacesController* window : ProfileWindows()) {
    if (window != this) {
      window->on_changed_.Notify();
    }
  }
}

}  // namespace bro
