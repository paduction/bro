#ifndef BRO_BROWSER_UI_WEBKIT_PIP_H_
#define BRO_BROWSER_UI_WEBKIT_PIP_H_

#include <memory>
#include <optional>

#include "base/callback_list.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/video_picture_in_picture_window_controller.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"

class VideoOverlayWindowViews;

namespace base {
template <typename T>
class NoDestructor;
}

namespace bro {

namespace webkit {
class WebKitPage;
}

// The video of a page shown by macOS's engine (webkit/webkit_page.h) in the
// same window as the other videos, with its controls, its audio player and
// its place in the sidebar. Such a video is protected: its picture can't be
// copied into a window as Chromium does, so the page itself goes there,
// reduced to its video, under the controls.
//
// One at a time, as Chromium's Picture-in-Picture window: this is its
// controller for these pages.
class WebKitPip : public content::VideoPictureInPictureWindowController,
                  public content::WebContentsObserver {
 public:
  WebKitPip(const WebKitPip&) = delete;
  WebKitPip& operator=(const WebKitPip&) = delete;

  // False if `page` plays no video that can go there.
  static bool Enter(webkit::WebKitPage* page);

  // content::PictureInPictureWindowController:
  void Show() override;
  void FocusInitiator() override;
  void Close(bool should_pause_video) override;
  void CloseAndFocusInitiator() override;
  void OnWindowDestroyed(bool should_pause_video) override;
  content::WebContents* GetWebContents() override;
  std::optional<gfx::Rect> GetWindowBoundsInScreen() override;
  content::WebContents* GetChildWebContents() override;
  std::optional<url::Origin> GetOrigin() override;

  // content::VideoPictureInPictureWindowController:
  content::VideoOverlayWindow* GetWindowForTesting() override;
  void UpdateLayerBounds() override;
  bool IsPlayerActive() override;
  void SkipAd() override {}
  void NextTrack() override;
  void PreviousTrack() override {}
  bool TogglePlayPause() override;
  void Play() override;
  void Pause() override;
  void ToggleMicrophone() override {}
  void ToggleCamera() override {}
  void HangUp() override {}
  void RequestMute(bool mute) override;
  bool GetMuteStatus() override;
  void PreviousSlide() override {}
  void NextSlide() override {}
  void SeekTo(base::TimeDelta time) override;
  const gfx::Rect& GetSourceBounds() const override;
  void GetMediaImage(
      const media_session::MediaImage& image,
      int minimum_size_px,
      int desired_size_px,
      content::MediaSession::GetMediaImageBitmapCallback callback) override;
  void SetOnWindowCreatedNotifyObserversCallback(
      base::OnceClosure callback) override;
  bool IsImmersive() const override;

 private:
  friend class base::NoDestructor<WebKitPip>;

  WebKitPip();
  ~WebKitPip() override;

  // content::WebContentsObserver:
  void WebContentsDestroyed() override;

  // The page's player changed, or the page went.
  void OnMedia();
  // The video back in its page, and no window.
  void End(bool pause);

  base::WeakPtr<webkit::WebKitPage> page_;
  std::unique_ptr<VideoOverlayWindowViews> window_;
  base::CallbackListSubscription media_;
  gfx::Size video_;
  gfx::Rect source_bounds_;
  bool ending_ = false;
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_WEBKIT_PIP_H_
