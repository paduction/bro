#include "bro/browser/ui/auto_pip.h"

#include <algorithm>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/browser/ui/webkit_pip.h"
#include "bro/browser/webkit/webkit_page.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/picture_in_picture/picture_in_picture_window_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/media_session.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/mojom/frame/user_activation_notification_type.mojom.h"
#include "ui/base/base_window.h"
#include "ui/display/screen.h"
#include "ui/gfx/geometry/rect.h"
#include "url/gurl.h"

namespace bro {

namespace {

// Whether the automatic PiP may take `contents`' video.
bool MayTakeVideo(content::WebContents* contents) {
  Profile* profile =
      profiles::BroProfileOf(contents);
  return !IsAutoPipExcluded(profile, contents->GetLastCommittedURL());
}

// The page whose video went into PiP when the user left its window: only
// that PiP closes when the user comes back (not one started by hand).
base::WeakPtr<content::WebContents>& PipOfLeftWindow() {
  static base::NoDestructor<base::WeakPtr<content::WebContents>> contents;
  return *contents;
}

void EnterPip(content::WebContents* contents) {
  // A page with no video, or several players, simply ignores the request.
  if (content::MediaSession* session =
          content::MediaSession::GetIfExists(contents)) {
    session->EnterPictureInPicture();
  }
}

// The video in PiP, kept by a script of Chrome's internal world (the
// page's own scripts don't see it) while the PiP closes.
constexpr char16_t kKeepPipVideo[] =
    u"(() => { const v = document.pictureInPictureElement;"
    u" if (v) self.broPipVideo = v; return !!v; })()";
constexpr char16_t kPipVideoFullscreen[] =
    u"(() => { const v = self.broPipVideo; delete self.broPipVideo;"
    u" if (!v || !v.isConnected) return false;"
    u" v.requestFullscreen().catch(() => {}); return true; })()";

// "Plein écran" in the PiP window: the video itself goes full screen, as
// with the player's own button, on the screen of the PiP window (the page
// moves to a window there when its own is elsewhere); the PiP ends.
void FullscreenPipVideo(tabs::TabInterface* tab,
                        const display::Display& display) {
  content::WebContents* contents = tab->GetContents();
  if (auto* page = webkit::WebKitPage::FromWebContents(contents);
      page && page->shown()) {
    SpacesController* controller =
        SpacesController::FromWindow(tab->GetBrowserWindowInterface());
    if (!controller) {
      return;
    }
    PictureInPictureWindowManager::GetInstance()->ExitPictureInPicture();
    ui::BaseWindow* window = tab->GetBrowserWindowInterface()->GetWindow();
    if (display::Screen::Get()->GetDisplayMatching(window->GetBounds()).id() !=
        display.id()) {
      controller->ShowOnDisplay(tab, display);
    } else {
      controller->ActivateTab(tab);
      window->Activate();
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&webkit::WebKitPage::ShowMediaFullscreen,
                       page->GetWeakPtr()),
        base::Milliseconds(400));
    return;
  }
  contents->GetPrimaryMainFrame()->ForEachRenderFrameHost(
      [&](content::RenderFrameHost* frame) {
        if (!frame->IsRenderFrameLive()) {
          return;
        }
        frame->ExecuteJavaScriptInIsolatedWorld(
            kKeepPipVideo,
            base::BindOnce(
                [](base::WeakPtr<content::WebContents> contents,
                   content::GlobalRenderFrameHostId frame_id,
                   const display::Display& display, base::Value found) {
                  tabs::TabInterface* tab =
                      contents ? tabs::TabInterface::MaybeGetFromContents(
                                     contents.get())
                               : nullptr;
                  SpacesController* controller =
                      tab ? SpacesController::FromWindow(
                                tab->GetBrowserWindowInterface())
                          : nullptr;
                  if (!found.is_bool() || !found.GetBool() || !controller) {
                    return;
                  }
                  ui::BaseWindow* window =
                      tab->GetBrowserWindowInterface()->GetWindow();
                  if (display::Screen::Get()
                          ->GetDisplayMatching(window->GetBounds())
                          .id() != display.id()) {
                    controller->ShowOnDisplay(tab, display);
                  } else {
                    controller->ActivateTab(tab);
                    window->Activate();
                  }
                  // The video back in the page first: ending the PiP while
                  // the video goes full screen races with the page's own
                  // exitPictureInPicture() (YouTube), left unanswered.
                  PictureInPictureWindowManager::GetInstance()
                      ->ExitPictureInPicture();
                  // Then full screen, once the window stands on that screen
                  // (macOS goes full screen on the window's display).
                  base::SequencedTaskRunner::GetCurrentDefault()
                      ->PostDelayedTask(
                          FROM_HERE,
                          base::BindOnce(
                              [](content::GlobalRenderFrameHostId frame_id) {
                                content::RenderFrameHost* frame =
                                    content::RenderFrameHost::FromID(frame_id);
                                if (!frame) {
                                  return;
                                }
                                // As if the user clicked in the page:
                                // full screen needs it.
                                frame->NotifyUserActivation(
                                    blink::mojom::
                                        UserActivationNotificationType::
                                            kInteraction);
                                frame->ExecuteJavaScriptInIsolatedWorld(
                                    kPipVideoFullscreen, base::DoNothing(),
                                    ISOLATED_WORLD_ID_CHROME_INTERNAL);
                              },
                              frame_id),
                          base::Milliseconds(400));
                },
                contents->GetWeakPtr(), frame->GetGlobalId(), display),
            ISOLATED_WORLD_ID_CHROME_INTERNAL);
      });
}

}  // namespace

void OnActiveTabChanged(content::WebContents* old_contents,
                        bool old_contents_audible,
                        content::WebContents* new_contents) {
  // The pages of macOS's engine: in the same window (webkit_pip.h), or in
  // macOS's own for a video in a frame. Not when the window is left
  // (OnWindowLeft): their full screen is a window of its own.
  if (new_contents) {
    if (auto* page = webkit::WebKitPage::FromWebContents(new_contents);
        page && page->shown()) {
      page->ExitPictureInPicture();
    }
  }
  if (old_contents) {
    if (auto* page = webkit::WebKitPage::FromWebContents(old_contents);
        page && page->shown()) {
      // Not again when it is there already, by hand (video_pip.h).
      if (old_contents_audible && !page->floating() &&
          MayTakeVideo(old_contents) && !WebKitPip::Enter(page)) {
        page->EnterPictureInPicture();
      }
      old_contents = nullptr;
    }
  }

  PictureInPictureWindowManager* pip =
      PictureInPictureWindowManager::GetInstance();

  // Back to the video's tab: the video returns to the page.
  if (new_contents && pip->GetWebContents() == new_contents) {
    pip->ExitPictureInPicture();
    return;
  }

  // Leaving a tab that plays sound: its video (if any) follows in PiP.
  if (old_contents && old_contents_audible &&
      pip->GetWebContents() != old_contents && MayTakeVideo(old_contents)) {
    EnterPip(old_contents);
  }
}

void OnWindowLeft(
    const std::vector<std::pair<content::WebContents*, bool>>& shown) {
  if (PictureInPictureWindowManager::GetInstance()->IsInPictureInPicture()) {
    return;
  }
  for (const auto& [contents, audible] : shown) {
    if (contents && audible && MayTakeVideo(contents)) {
      EnterPip(contents);
      PipOfLeftWindow() = contents->GetWeakPtr();
      return;
    }
  }
}

void OnWindowReturned(const std::vector<content::WebContents*>& shown) {
  PictureInPictureWindowManager* pip =
      PictureInPictureWindowManager::GetInstance();
  content::WebContents* left = PipOfLeftWindow().get();
  if (left && pip->GetWebContents() == left &&
      std::ranges::contains(shown, left)) {
    pip->ExitPictureInPicture();
    PipOfLeftWindow() = nullptr;
  }
}

bool IsAutoPipExcluded(Profile* profile, const GURL& url) {
  HostContentSettingsMap* map =
      HostContentSettingsMapFactory::GetForProfile(profile);
  return map && url.SchemeIsHTTPOrHTTPS() &&
         map->GetContentSetting(url, url,
                                ContentSettingsType::AUTO_PICTURE_IN_PICTURE) ==
             CONTENT_SETTING_BLOCK;
}

void SetAutoPipExcluded(Profile* profile, const GURL& url, bool excluded) {
  HostContentSettingsMap* map =
      HostContentSettingsMapFactory::GetForProfile(profile);
  if (!map || !url.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  // Back to the default, unless the default blocks (then: allowed here).
  const bool default_blocks =
      map->GetDefaultContentSetting(
          ContentSettingsType::AUTO_PICTURE_IN_PICTURE) ==
      CONTENT_SETTING_BLOCK;
  map->SetContentSettingDefaultScope(
      url, GURL(), ContentSettingsType::AUTO_PICTURE_IN_PICTURE,
      excluded         ? CONTENT_SETTING_BLOCK
      : default_blocks ? CONTENT_SETTING_ALLOW
                       : CONTENT_SETTING_DEFAULT);
}

void AllowAutoPictureInPicture(Profile* profile) {
  HostContentSettingsMap* map =
      HostContentSettingsMapFactory::GetForProfile(profile);
  if (map && map->GetDefaultContentSetting(
                 ContentSettingsType::AUTO_PICTURE_IN_PICTURE) ==
                 CONTENT_SETTING_ASK) {
    map->SetDefaultContentSetting(ContentSettingsType::AUTO_PICTURE_IN_PICTURE,
                                  CONTENT_SETTING_ALLOW);
  }
}

void OpenVideoInNewWindow(content::WebContents* contents,
                          const gfx::Rect& pip_bounds,
                          bool fullscreen) {
  if (!contents) {
    return;
  }
  // Posted: the PiP window that called us closes along the way.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<content::WebContents> contents,
             const gfx::Rect& pip_bounds, bool fullscreen) {
            tabs::TabInterface* tab =
                contents ? tabs::TabInterface::MaybeGetFromContents(
                               contents.get())
                         : nullptr;
            SpacesController* controller =
                tab ? SpacesController::FromWindow(
                          tab->GetBrowserWindowInterface())
                    : nullptr;
            if (!controller) {
              return;
            }
            const display::Display display =
                display::Screen::Get()->GetDisplayMatching(pip_bounds);
            if (fullscreen) {
              FullscreenPipVideo(tab, display);
              return;
            }
            controller->ShowOnDisplay(tab, display);
            // The page is on screen again: the video goes back into it.
            PictureInPictureWindowManager::GetInstance()
                ->ExitPictureInPicture();
          },
          contents->GetWeakPtr(), pip_bounds, fullscreen));
}

}  // namespace bro
