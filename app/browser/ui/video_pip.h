#ifndef BRO_BROWSER_UI_VIDEO_PIP_H_
#define BRO_BROWSER_UI_VIDEO_PIP_H_

#include <set>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "content/public/browser/media_player_id.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "services/media_session/public/mojom/media_session.mojom.h"

namespace bro {

// The mini player (Picture-in-Picture) by hand, on the page in sight: its
// button in the page's bar and in the tab's row, the tab's menu, ⇧⌘P. The
// automatic one, when the user leaves the tab, is in auto_pip.h.
//
// Knows whether the page has a video for it: one the page's media session
// can send there (the one that plays, or that was paused), or, with several
// players in the page, the one that is heard.
class VideoPip : public content::WebContentsObserver,
                 public media_session::mojom::MediaSessionObserver,
                 public content::WebContentsUserData<VideoPip> {
 public:
  VideoPip(const VideoPip&) = delete;
  VideoPip& operator=(const VideoPip&) = delete;
  ~VideoPip() override;

  // `contents`' own, made the first time.
  static VideoPip* For(content::WebContents* contents);

  // The page has a video for the mini player, or in it.
  bool IsAvailable() const;
  bool IsInMiniPlayer() const;
  // Into the mini player, or back into the page.
  void Toggle();

  // One of the two above may have changed.
  base::CallbackListSubscription RegisterOnChanged(
      base::RepeatingClosure callback);

  // content::WebContentsObserver:
  void MediaStartedPlaying(const MediaPlayerInfo& info,
                           const content::MediaPlayerId& id) override;
  void MediaStoppedPlaying(const MediaPlayerInfo& info,
                           const content::MediaPlayerId& id,
                           MediaStoppedReason reason) override;
  void MediaDestroyed(const content::MediaPlayerId& id) override;
  void MediaPictureInPictureChanged(bool is_picture_in_picture) override;
  void OnAudioStateChanged(bool audible) override;
  void MediaSessionCreated(content::MediaSession* session) override;
  void PrimaryPageChanged(content::Page& page) override;

  // media_session::mojom::MediaSessionObserver:
  void MediaSessionInfoChanged(
      media_session::mojom::MediaSessionInfoPtr info) override {}
  void MediaSessionMetadataChanged(
      const std::optional<media_session::MediaMetadata>& metadata) override {}
  void MediaSessionActionsChanged(
      const std::vector<media_session::mojom::MediaSessionAction>& actions)
      override;
  void MediaSessionImagesChanged(
      const base::flat_map<media_session::mojom::MediaSessionImageType,
                           std::vector<media_session::MediaImage>>& images)
      override {}
  void MediaSessionPositionChanged(
      const std::optional<media_session::MediaPosition>& position) override {}

 private:
  friend class content::WebContentsUserData<VideoPip>;

  explicit VideoPip(content::WebContents* contents);

  void ObserveSession();
  void Changed();
  // Several players: the largest video that plays in the frame heard.
  void EnterByScript();

  // The media session can send its video there.
  bool session_offers_ = false;
  // Videos with sound, playing.
  std::set<content::MediaPlayerId> playing_;
  bool last_available_ = false;
  bool last_in_mini_player_ = false;
  base::RepeatingClosureList on_changed_;
  base::CallbackListSubscription webkit_media_;
  mojo::Receiver<media_session::mojom::MediaSessionObserver> session_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

// The next mini player opens as a window, even if the last one was docked in
// the sidebar as an audio player: asked for on the page in sight, it is to
// go on watching. True once per SetNextPipFloats(true), just after it.
void SetNextPipFloats(bool floats);
bool TakeNextPipFloats();

}  // namespace bro

#endif  // BRO_BROWSER_UI_VIDEO_PIP_H_
