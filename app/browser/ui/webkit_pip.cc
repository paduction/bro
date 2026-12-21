#include "bro/browser/ui/webkit_pip.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/spaces/link_rules.h"
#include "bro/browser/ui/pip_controls.h"
#include "bro/browser/webkit/webkit_page.h"
#include "chrome/browser/picture_in_picture/picture_in_picture_window_manager.h"
#include "chrome/browser/ui/views/overlay/video_overlay_window_views.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "services/media_session/public/cpp/media_image.h"
#include "services/media_session/public/cpp/media_position.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "url/origin.h"

namespace bro {

namespace {

WebKitPip& Instance() {
  static base::NoDestructor<WebKitPip> instance;
  return *instance;
}

}  // namespace

WebKitPip::WebKitPip() = default;
WebKitPip::~WebKitPip() = default;

// static
bool WebKitPip::Enter(webkit::WebKitPage* page) {
  PictureInPictureWindowManager* manager =
      PictureInPictureWindowManager::GetInstance();
  if (!page->CanFloatVideo() || manager->IsPictureInPictureDisabled()) {
    return false;
  }
  manager->ExitPictureInPicture();
  WebKitPip& pip = Instance();
  if (pip.window_) {
    return false;
  }
  pip.page_ = page->GetWeakPtr();
  pip.Observe(page->web_contents());
  manager->EnterPictureInPictureWithController(&pip);
  return true;
}

void WebKitPip::Show() {
  if (window_ || !page_) {
    return;
  }
  video_ = page_->media().video;
  // Its place in the page is not known here: the window opens in its corner.
  page_->FloatVideo(true);
  window_ = VideoOverlayWindowViews::Create(this);
  window_->BroSetNativeVideo();
  window_->SetPlayPauseButtonVisibility(true);
  window_->UpdateNaturalSize(video_);
  window_->SetSourceTitle(
      base::UTF8ToUTF16(spaces::SiteOf(web_contents()->GetLastCommittedURL())));
  media_ = page_->RegisterOnMedia(
      base::BindRepeating(&WebKitPip::OnMedia, base::Unretained(this)));
  OnMedia();
  window_->ShowInactive();
  UpdateLayerBounds();
}

void WebKitPip::OnMedia() {
  if (!window_ || ending_) {
    return;
  }
  // Another page took its place, or none.
  if (!page_ || !page_->shown() || !page_->floating()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&WebKitPip::End, base::Unretained(this),
                                  /*pause=*/false));
    return;
  }
  const webkit::WebKitPage::Media& media = page_->media();
  // Between two episodes: the last one's title stays.
  if (!media.present) {
    window_->SetPlaybackState(content::VideoOverlayWindow::kPaused);
    return;
  }
  if (!media.video.IsEmpty() && media.video != video_) {
    video_ = media.video;
    window_->UpdateNaturalSize(video_);
  }
  window_->SetPlaybackState(
      media.playing ? content::VideoOverlayWindow::kPlaying
      : media.ended ? content::VideoOverlayWindow::kEndOfVideo
                    : content::VideoOverlayWindow::kPaused);
  window_->SetNextTrackButtonVisibility(media.has_next);
  window_->SetMediaMuted(media.muted);
  if (media.duration.is_positive()) {
    base::TimeDelta position = media.position;
    if (media.playing) {
      position += (base::TimeTicks::Now() - media.at) * media.rate;
    }
    window_->SetMediaPosition(media_session::MediaPosition(
        media.playing ? media.rate : 0, media.duration,
        std::min(position, media.duration), media.ended));
  }
  window_->bro_controls()->SetMedia(media.title, media.artist,
                                    page_->media_artwork());
}

void WebKitPip::End(bool pause) {
  if (!window_ || ending_) {
    return;
  }
  ending_ = true;
  media_ = {};
  if (window_->IsVisible()) {
    window_->Hide();
  }
  if (page_) {
    if (pause) {
      page_->PlayMedia(false);
    }
    page_->FloatVideo(false);
  }
  // The manager forgets this window (it calls Close() again, for nothing).
  PictureInPictureWindowManager::GetInstance()->ExitPictureInPicture();
  // Its own buttons may be calling.
  if (window_) {
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(window_));
  }
  page_ = nullptr;
  Observe(nullptr);
  ending_ = false;
}

void WebKitPip::Close(bool should_pause_video) {
  End(should_pause_video);
}

void WebKitPip::FocusInitiator() {
  if (web_contents() && web_contents()->GetDelegate()) {
    web_contents()->GetDelegate()->ActivateContents(web_contents());
  }
}

void WebKitPip::CloseAndFocusInitiator() {
  base::WeakPtr<content::WebContents> contents =
      web_contents() ? web_contents()->GetWeakPtr() : nullptr;
  End(/*pause=*/false);
  if (contents && contents->GetDelegate()) {
    contents->GetDelegate()->ActivateContents(contents.get());
  }
}

void WebKitPip::OnWindowDestroyed(bool should_pause_video) {
  // Closed by the system, not by End(), which lets it go first.
  if (window_ && window_->IsClosed()) {
    End(should_pause_video);
  }
}

void WebKitPip::WebContentsDestroyed() {
  End(/*pause=*/false);
}

content::WebContents* WebKitPip::GetWebContents() {
  return web_contents();
}

std::optional<gfx::Rect> WebKitPip::GetWindowBoundsInScreen() {
  return window_ ? std::optional(window_->GetBounds()) : std::nullopt;
}

content::WebContents* WebKitPip::GetChildWebContents() {
  return nullptr;
}

std::optional<url::Origin> WebKitPip::GetOrigin() {
  return web_contents() ? std::optional(url::Origin::Create(
                              web_contents()->GetLastCommittedURL()))
                        : std::nullopt;
}

content::VideoOverlayWindow* WebKitPip::GetWindowForTesting() {
  return window_.get();
}

void WebKitPip::UpdateLayerBounds() {
  if (window_ && page_ && !ending_) {
    page_->PlaceVideo(window_->GetNativeView(), window_->BroVideoBounds(),
                      window_->BroVideoRadius(), window_->BroShowsVideo());
  }
}

bool WebKitPip::IsPlayerActive() {
  return page_ && page_->media().playing;
}

void WebKitPip::NextTrack() {
  if (page_) {
    page_->NextMedia();
  }
}

bool WebKitPip::TogglePlayPause() {
  const bool play = !IsPlayerActive();
  if (page_) {
    page_->PlayMedia(play);
  }
  return play;
}

void WebKitPip::Play() {
  if (page_) {
    page_->PlayMedia(true);
  }
}

void WebKitPip::Pause() {
  if (page_) {
    page_->PlayMedia(false);
  }
}

void WebKitPip::RequestMute(bool mute) {
  if (page_) {
    page_->MuteMedia(mute);
  }
}

bool WebKitPip::GetMuteStatus() {
  return page_ && page_->media().muted;
}

void WebKitPip::SeekTo(base::TimeDelta time) {
  if (page_) {
    page_->SeekMedia(time);
  }
}

const gfx::Rect& WebKitPip::GetSourceBounds() const {
  return source_bounds_;
}

void WebKitPip::GetMediaImage(
    const media_session::MediaImage& image,
    int minimum_size_px,
    int desired_size_px,
    content::MediaSession::GetMediaImageBitmapCallback callback) {
  std::move(callback).Run(SkBitmap());
}

void WebKitPip::SetOnWindowCreatedNotifyObserversCallback(
    base::OnceClosure callback) {}

bool WebKitPip::IsImmersive() const {
  return false;
}

}  // namespace bro
