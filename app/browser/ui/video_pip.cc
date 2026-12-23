#include "bro/browser/ui/video_pip.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/time/time.h"
#include "bro/browser/ui/webkit_pip.h"
#include "bro/browser/webkit/webkit_page.h"
#include "chrome/browser/picture_in_picture/picture_in_picture_window_manager.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "content/public/browser/media_session.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/mojom/frame/user_activation_notification_type.mojom.h"

namespace bro {

namespace {

// Until when the next mini player floats (SetNextPipFloats()).
base::TimeTicks g_floats_until;

// A script of Chrome's internal world: the page's own don't see it.
constexpr char16_t kEnterPip[] =
    u"(() => { const area = v => v.clientWidth * v.clientHeight;"
    u" const v = [...document.querySelectorAll('video')]"
    u".filter(v => !v.paused && !v.ended && v.videoWidth)"
    u".sort((a, b) => (a.muted - b.muted) || (area(b) - area(a)))[0];"
    u" if (!v) return false; v.disablePictureInPicture = false;"
    u" v.requestPictureInPicture().catch(() => {}); return true; })()";

webkit::WebKitPage* ShownWebKitPage(content::WebContents* contents) {
  auto* page = webkit::WebKitPage::FromWebContents(contents);
  return page && page->shown() ? page : nullptr;
}

}  // namespace

VideoPip::VideoPip(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<VideoPip>(*contents) {
  ObserveSession();
}

VideoPip::~VideoPip() = default;

// static
VideoPip* VideoPip::For(content::WebContents* contents) {
  CreateForWebContents(contents);
  VideoPip* pip = FromWebContents(contents);
  // The page of macOS's engine comes and goes with the navigations.
  if (auto* page = ShownWebKitPage(contents); page && !pip->webkit_media_) {
    pip->webkit_media_ = page->RegisterOnMedia(
        base::BindRepeating(&VideoPip::Changed, base::Unretained(pip)));
  }
  return pip;
}

bool VideoPip::IsAvailable() const {
  if (const auto* page = ShownWebKitPage(web_contents())) {
    return page->floating() ||
           (page->media().playing && !page->media().video.IsEmpty());
  }
  return IsInMiniPlayer() || session_offers_ ||
         (!playing_.empty() && web_contents()->IsCurrentlyAudible());
}

bool VideoPip::IsInMiniPlayer() const {
  if (const auto* page = ShownWebKitPage(web_contents())) {
    return page->floating();
  }
  return web_contents()->HasPictureInPictureVideo();
}

void VideoPip::Toggle() {
  if (IsInMiniPlayer()) {
    PictureInPictureWindowManager::GetInstance()->ExitPictureInPicture();
    return;
  }
  if (!IsAvailable()) {
    return;
  }
  SetNextPipFloats(true);
  if (auto* page = ShownWebKitPage(web_contents())) {
    if (WebKitPip::Enter(page)) {
      page->SetFloatsByHand();
    } else {
      // In a frame of the page: macOS's own window.
      SetNextPipFloats(false);
      page->EnterPictureInPicture();
    }
    return;
  }
  if (session_offers_) {
    content::MediaSession::Get(web_contents())->EnterPictureInPicture();
  } else {
    EnterByScript();
  }
}

void VideoPip::EnterByScript() {
  content::RenderFrameHost* frame =
      playing_.empty() ? nullptr
                       : content::RenderFrameHost::FromID(
                             playing_.rbegin()->frame_routing_id);
  if (!frame || !frame->IsRenderFrameLive()) {
    return;
  }
  // As if the user clicked in the page: Picture-in-Picture needs it.
  frame->NotifyUserActivation(
      blink::mojom::UserActivationNotificationType::kInteraction);
  frame->ExecuteJavaScriptInIsolatedWorld(kEnterPip, base::DoNothing(),
                                          ISOLATED_WORLD_ID_CHROME_INTERNAL);
}

base::CallbackListSubscription VideoPip::RegisterOnChanged(
    base::RepeatingClosure callback) {
  return on_changed_.Add(std::move(callback));
}

void VideoPip::MediaStartedPlaying(const MediaPlayerInfo& info,
                                   const content::MediaPlayerId& id) {
  if (info.has_video && info.has_audio) {
    playing_.insert(id);
  }
  ObserveSession();
  Changed();
}

void VideoPip::MediaStoppedPlaying(const MediaPlayerInfo& info,
                                   const content::MediaPlayerId& id,
                                   MediaStoppedReason reason) {
  playing_.erase(id);
  Changed();
}

void VideoPip::MediaDestroyed(const content::MediaPlayerId& id) {
  playing_.erase(id);
  Changed();
}

void VideoPip::MediaPictureInPictureChanged(bool is_picture_in_picture) {
  Changed();
}

void VideoPip::OnAudioStateChanged(bool audible) {
  Changed();
}

void VideoPip::MediaSessionCreated(content::MediaSession* session) {
  ObserveSession();
}

void VideoPip::PrimaryPageChanged(content::Page& page) {
  webkit_media_ = {};
  Changed();
}

void VideoPip::MediaSessionActionsChanged(
    const std::vector<media_session::mojom::MediaSessionAction>& actions) {
  session_offers_ = std::ranges::contains(
      actions,
      media_session::mojom::MediaSessionAction::kEnterPictureInPicture);
  Changed();
}

void VideoPip::ObserveSession() {
  if (session_.is_bound()) {
    return;
  }
  // Made with the page's first player, not before.
  if (content::MediaSession* session =
          content::MediaSession::GetIfExists(web_contents())) {
    session->AddObserver(session_.BindNewPipeAndPassRemote());
  }
}

void VideoPip::Changed() {
  const bool available = IsAvailable();
  const bool in_mini_player = IsInMiniPlayer();
  if (available == last_available_ &&
      in_mini_player == last_in_mini_player_) {
    return;
  }
  last_available_ = available;
  last_in_mini_player_ = in_mini_player;
  on_changed_.Notify();
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(VideoPip);

void SetNextPipFloats(bool floats) {
  g_floats_until =
      floats ? base::TimeTicks::Now() + base::Seconds(2) : base::TimeTicks();
}

bool TakeNextPipFloats() {
  return base::TimeTicks::Now() <
         std::exchange(g_floats_until, base::TimeTicks());
}

}  // namespace bro
