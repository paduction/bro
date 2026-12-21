#ifndef BRO_BROWSER_UI_PIP_CONTROLS_H_
#define BRO_BROWSER_UI_PIP_CONTROLS_H_

#include <cstdint>
#include <memory>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "bro/browser/ui/bro_icons.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "services/media_session/public/cpp/media_position.h"
#include "services/media_session/public/mojom/media_session.mojom.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/view.h"

class SkBitmap;

namespace content {
class WebContents;
}

namespace views {
class Label;
}

namespace bro {

// The video Picture-in-Picture window's controls as Bro draws them
// (docs/design/pip-video.png), and the audio player it shrinks to
// (docs/design/pip-lecteur-audio.png). Chromium's window
// (video_overlay_window_views.cc) sizes this view to the window, feeds it the
// playback state and hides its own controls.
class PipControls : public views::View {
  METADATA_HEADER(PipControls, views::View)

 public:
  struct Actions {
    Actions();
    Actions(Actions&&);
    Actions& operator=(Actions&&);
    ~Actions();

    base::RepeatingClosure play_pause;
    base::RepeatingClosure next_track;
    base::RepeatingClosure toggle_mute;
    base::RepeatingClosure back_to_tab;
    base::RepeatingClosure close;
    // The prototype's "Agrandir" (docs/design/etape-2): the video on screen
    // `display_id`, large (the window enlarged there) or full screen (the
    // video's own). Null: no button (no window to put the page back in).
    base::RepeatingCallback<void(int64_t display_id, bool full)> show_on;
    // From the large video back to the small window.
    base::RepeatingClosure to_pip;
    // true: to the audio player, false: back to the video.
    base::RepeatingCallback<void(bool)> audio_mode;
    // To this fraction of the duration.
    base::RepeatingCallback<void(double)> seek;
    // "Ancrer dans la barre latérale" (true), or back to a floating window.
    base::RepeatingCallback<void(bool)> dock;
    // Docked, the pointer comes on the card (true) or leaves it: the audio
    // player's window grows by kDockOutset for the buttons on its corner.
    base::RepeatingCallback<void(bool)> dock_hover;
  };

  // Docked, the audio player's buttons stand out of its top right corner
  // (top: -7px; right: -5px): the window takes this much more, hovered.
  static constexpr int kDockOutsetTop = 8;
  static constexpr int kDockOutsetRight = 6;

  PipControls(content::WebContents* contents, Actions actions);
  PipControls(const PipControls&) = delete;
  PipControls& operator=(const PipControls&) = delete;
  ~PipControls() override;

  void SetAudioMode(bool audio);
  bool audio_mode() const { return audio_mode_; }
  // The large video: the prototype's bar along the bottom (play, next,
  // title, screens, back to the small window, full screen, close) instead
  // of the small window's controls.
  void SetLargeMode(bool large);
  bool large_mode() const { return large_mode_; }
  // Whether the window can be docked (a Bro window's sidebar shows it):
  // the floating window's "Ancrer" button.
  void SetCanDock(bool can_dock);
  // Docked in the sidebar: the card's controls in its colors, over a
  // transparent window (the sidebar draws the card under it). `extended`:
  // the window holds the corner buttons' outset.
  void SetDocked(bool docked, bool dark, SkColor accent);
  bool docked() const { return docked_; }
  void SetDockExtended(bool extended);
  // Docked video: where the video goes in a window of `size` (padding 6px,
  // 16:9).
  static gfx::Rect DockVideoBounds(const gfx::Size& size);
  // Development aid (--bro-pip-audio-test=menu).
  void ShowScreenMenuForTest() { ToggleScreenMenu(); }
  void SetPlaying(bool playing);
  void SetPlayPauseVisible(bool visible);
  void SetHasNextTrack(bool has_next);
  void SetMuted(bool muted);
  // The media's position: the times and the progress follow it while it
  // plays (Chromium's progress view stops telling once hidden).
  void SetMediaPosition(const media_session::MediaPosition& position);
  // The page's name for its site ("YouTube"), from the media session.
  void SetSourceTitle(const std::u16string& source);
  // For a page without a media session (webkit_pip.h), in its place.
  void SetMedia(const std::u16string& title,
                const std::u16string& artist,
                const gfx::ImageSkia& artwork);

  // Whether a control (not the background) is at `point`, in this view's
  // coordinates: the window is dragged everywhere else.
  bool HasControlAt(const gfx::Point& point) const;

  // views::View:
  void Layout(PassKey) override;
  void OnPaint(gfx::Canvas* canvas) override;
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;

 private:
  class Button;
  class Progress;
  class Artwork;
  class DockView;
  class ScreenSwitch;
  class ScreenMenu;

  // Shows or hides each control for the mode (small video, audio player,
  // large video).
  void UpdateVisibility();
  void LayoutLarge();
  // "Agrandir": the screens menu, above the window.
  void ToggleScreenMenu();
  void CloseScreenMenuSoon();
  // The screen the window is on.
  int64_t CurrentDisplayId() const;

  void UpdateTexts();
  // The times and progress at the current position.
  void UpdateTime();
  void ShowArtwork(const SkBitmap& bitmap);

  // media_session::mojom::MediaSessionObserver, through `observer_`.
  class Observer;
  void OnMetadata(const std::u16string& title, const std::u16string& artist);
  void OnArtworkImages(const std::vector<media_session::MediaImage>& images);

  raw_ptr<content::WebContents> contents_;
  Actions actions_;
  bool audio_mode_ = false;
  bool large_mode_ = false;
  bool playing_ = false;
  std::optional<media_session::MediaPosition> position_;
  base::RepeatingTimer time_timer_;
  bool play_visible_ = true;
  std::u16string media_title_;
  std::u16string source_title_;
  std::u16string artist_;
  bool can_dock_ = false;
  bool docked_ = false;
  bool dock_extended_ = false;

  // Video.
  raw_ptr<Button> back_to_tab_ = nullptr;
  raw_ptr<Button> dock_ = nullptr;
  raw_ptr<Button> audio_ = nullptr;
  raw_ptr<Button> expand_ = nullptr;
  raw_ptr<Button> close_ = nullptr;
  raw_ptr<Button> play_ = nullptr;
  raw_ptr<Button> next_ = nullptr;
  raw_ptr<Button> mute_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> time_ = nullptr;
  raw_ptr<Progress> seek_area_ = nullptr;  // Above the bottom row.

  // Audio player.
  raw_ptr<Artwork> artwork_ = nullptr;
  raw_ptr<views::Label> subtitle_ = nullptr;
  raw_ptr<Button> video_ = nullptr;
  raw_ptr<Button> audio_dock_ = nullptr;
  raw_ptr<Button> audio_play_ = nullptr;
  raw_ptr<Button> audio_next_ = nullptr;
  raw_ptr<views::Label> elapsed_ = nullptr;
  raw_ptr<views::Label> duration_ = nullptr;
  raw_ptr<Progress> audio_progress_ = nullptr;

  // Large video.
  raw_ptr<Button> large_play_ = nullptr;
  raw_ptr<Button> large_next_ = nullptr;
  raw_ptr<views::Label> large_title_ = nullptr;
  raw_ptr<views::Label> large_elapsed_ = nullptr;
  raw_ptr<views::Label> large_duration_ = nullptr;
  raw_ptr<Progress> large_progress_ = nullptr;
  raw_ptr<ScreenSwitch> large_screens_ = nullptr;
  raw_ptr<Button> large_to_pip_ = nullptr;
  raw_ptr<Button> large_full_ = nullptr;
  raw_ptr<Button> large_close_ = nullptr;

  // Docked: the card's controls.
  raw_ptr<DockView> dock_view_ = nullptr;

  std::unique_ptr<ScreenMenu> screen_menu_;
  // When the menu last closed: the click on "Agrandir" that closed it does
  // not open it again.
  base::TimeTicks screen_menu_closed_;

  std::unique_ptr<Observer> observer_;
  base::WeakPtrFactory<PipControls> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_PIP_CONTROLS_H_
