#ifndef BRO_BROWSER_UI_PIP_HOOK_H_
#define BRO_BROWSER_UI_PIP_HOOK_H_

#include <memory>

#include "base/functional/callback.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/native_ui_types.h"

namespace content {
class WebContents;
}

// The video Picture-in-Picture window's "Ouvrir dans une nouvelle fenêtre"
// and "Plein écran sur cet écran" buttons. Dependency-light: Chromium's
// overlay window calls it.
namespace bro {

// `contents`: the page playing the video; `pip_bounds`: the PiP window's
// screen bounds (the new window opens on that screen); `fullscreen`: the
// window then goes full screen there.
using PipNewWindowHandler =
    base::RepeatingCallback<void(content::WebContents* contents,
                                 const gfx::Rect& pip_bounds,
                                 bool fullscreen)>;

void SetPipNewWindowHandler(PipNewWindowHandler handler);

// Whether the PiP window shows the buttons (Bro windows only).
bool HasPipNewWindowHandler();

void OpenPipVideoInNewWindow(content::WebContents* contents,
                             const gfx::Rect& pip_bounds,
                             bool fullscreen);

// "Ancrer dans la barre latérale" (the prototype's "Teinte et lecteur
// intégré", 1d–1f): the PiP window becomes a card at the bottom of the
// sidebar of the video's window, above the extensions: the audio player in
// two rows, or the video with its title.

// The PiP window, told of its place.
class PipDockClient {
 public:
  // The card moved, changed size or colors, or can no longer be shown (the
  // window then floats until it can again).
  virtual void OnPipDockChanged() = 0;

 protected:
  virtual ~PipDockClient() = default;
};

// The sidebar's place for one PiP window, while it lives.
class PipDock {
 public:
  virtual ~PipDock() = default;

  // Shows the card (`audio`: the audio player's shape, otherwise the
  // video's), or hides it.
  virtual void Show(bool audio) = 0;
  virtual void Hide() = 0;
  // The card in screen coordinates; empty while the sidebar can't show it
  // (collapsed, hidden).
  virtual gfx::Rect GetBounds() const = 0;
  // The browser window the card is in.
  virtual gfx::NativeView GetParentView() const = 0;
  // The sidebar's colors.
  virtual bool IsDark() const = 0;
  virtual SkColor GetAccent() const = 0;
  // Whether the user docked the player last (the next one docks itself),
  // kept in the profile.
  virtual bool IsPreferred() const = 0;
  virtual void SetPreferred(bool docked) = 0;
};

// The card's height for its width: the audio player's two rows (padding 8px
// 8px 4px: a 32 px row and a 16 px one, 4 apart), or the video at 16:9
// (padding 6px 6px 8px) and its 16 px title, 7 under it.
inline int PipDockHeight(int width, bool audio) {
  if (audio) {
    return 8 + 32 + 4 + 16 + 4;
  }
  return 6 + ((width - 12) * 9 + 8) / 16 + 7 + 16 + 8;
}

using PipDockFactory =
    base::RepeatingCallback<std::unique_ptr<PipDock>(content::WebContents*,
                                                     PipDockClient*)>;
void SetPipDockFactory(PipDockFactory factory);
// The place for `contents`' PiP window in the sidebar of its window; null
// without one (not a Bro window).
std::unique_ptr<PipDock> CreatePipDock(content::WebContents* contents,
                                       PipDockClient* client);

// Whether `contents` may start its media unseen and without a gesture.
// Always false since Bro dropped its playlists; kept because Chromium's
// autoplay policy (chrome_content_browser_client.cc) still asks.
bool IsPlaylistContents(content::WebContents* contents);

}  // namespace bro

#endif  // BRO_BROWSER_UI_PIP_HOOK_H_
