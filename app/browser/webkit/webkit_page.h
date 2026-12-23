#ifndef BRO_BROWSER_WEBKIT_WEBKIT_PAGE_H_
#define BRO_BROWSER_WEBKIT_WEBKIT_PAGE_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "components/zoom/zoom_observer.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/native_ui_types.h"
#include "url/gurl.h"

namespace gfx {
class Image;
class Rect;
}

namespace content {
class BrowserContext;
}

namespace bro::webkit {

// A tab's page shown by macOS's engine (a WKWebView), which plays what
// Chromium cannot without a Widevine license (webkit_sites.h). The tab stays a
// Chromium tab, its own page empty at the same address (webkit_hook.h), with
// this page's title, address and icon; WebKitHosts (ui/webkit_hosts.h) puts
// view() over it. Gone when the tab goes elsewhere, sleeps or closes.
//
// The page keeps its navigations: signing in goes through Google or Apple and
// comes back to the same cookies. Those are WebKit's, apart from Chromium's:
// one store for each profile and separated Space.
class WebKitPage : public content::WebContentsObserver,
                   public zoom::ZoomObserver,
                   public content::WebContentsUserData<WebKitPage> {
 public:
  // `contents`' navigation to `url` will commit as an empty page: from then
  // on, this shows `url`.
  static void Prepare(content::WebContents* contents, const GURL& url);

  WebKitPage(const WebKitPage&) = delete;
  WebKitPage& operator=(const WebKitPage&) = delete;
  ~WebKitPage() override;

  // Over the tab's page now.
  bool shown() const { return shown_; }
  gfx::NativeView view() const;
  // The page's corners, and how much of its left side the floating sidebar
  // covers (a native view draws over everything Bro paints in the window).
  void Fit(const gfx::RoundedCornersF& radii, int covered_left);
  void Focus();

  void Reload();
  // Whether the page had a page of its own there, and goes to it.
  bool GoToOffset(int offset);
  bool CanGoToOffset(int offset) const;
  bool IsPlaying() const;

  // The player the page plays with, or played with last
  // (webkit_media_script.h).
  struct Media {
    bool present = false;
    bool playing = false;
    bool muted = false;
    bool ended = false;
    bool has_next = false;
    std::u16string title;
    std::u16string artist;
    // Zero: unknown, or endless.
    base::TimeDelta duration;
    // At `at`, and since then at `rate`.
    base::TimeDelta position;
    base::TimeTicks at;
    double rate = 1;
    // Empty: no picture in the page.
    gfx::Size video;
    // In the page itself, not in one it frames.
    bool main_frame = true;
  };
  const Media& media() const { return media_; }
  const gfx::ImageSkia& media_artwork() const { return media_artwork_; }
  // `callback`: media() or its artwork changed, or the page goes.
  base::CallbackListSubscription RegisterOnMedia(
      base::RepeatingClosure callback);
  void PlayMedia(bool play);
  void NextMedia();
  void MuteMedia(bool mute);
  void SeekMedia(base::TimeDelta position);
  void ShowMediaFullscreen();

  // Out of its tab, reduced to its video, for a window of Bro's
  // (ui/webkit_pip.h). WebKitHosts leaves it there.
  bool CanFloatVideo() const;
  void FloatVideo(bool floating);
  bool floating() const { return floating_; }
  // By the user, with its tab in sight: it stays there (ui/video_pip.h).
  void SetFloatsByHand();
  bool floats_by_hand() const { return floats_by_hand_; }
  // While it floats: in `window`'s view, under all that Bro paints there.
  void PlaceVideo(gfx::NativeView window,
                  const gfx::Rect& bounds,
                  int radius,
                  bool visible);

  // Otherwise: the video that plays, in macOS's Picture-in-Picture window
  // (auto_pip.h), and back: only one that this put there.
  void EnterPictureInPicture();
  void ExitPictureInPicture();
  // Over a connection macOS trusts, all of it.
  bool IsSecure() const;

  // For the delegate (webkit_page.mm).
  void OnTitle(const std::u16string& title);
  void OnUrl(const GURL& url);
  void OnIcon(const GURL& icon_url, const gfx::Image& icon);
  void OnPlayingChanged();
  void OnMedia(Media media);
  void OnMediaArtwork(const gfx::Image& artwork);
  void OnPageLeft();
  void OpenInTab(const GURL& url, bool foreground);
  // With Chromium's downloads, so without the cookies this page has.
  void Download(const GURL& url);

  // Once, when this goes: the view must leave its window.
  base::CallbackListSubscription RegisterOnGone(base::OnceClosure callback);

  // A page is shown or goes, in any window.
  static base::CallbackListSubscription RegisterOnChanged(
      base::RepeatingClosure callback);
  // Where the sites' icons are kept for the sidebar (set by WebKitHosts).
  using IconStore = base::RepeatingCallback<
      void(content::WebContents*, const GURL& icon_url, const gfx::Image&)>;
  static void SetIconStore(IconStore store);

  base::WeakPtr<WebKitPage> GetWeakPtr() { return weak_factory_.GetWeakPtr(); }

 private:
  friend class content::WebContentsUserData<WebKitPage>;
  struct Views;

  explicit WebKitPage(content::WebContents* contents);

  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* handle) override;
  void DidUpdateAudioMutingState(bool muted) override;
  void WasDiscarded() override;

  // zoom::ZoomObserver:
  void OnZoomControllerDestroyed(zoom::ZoomController* controller) override;
  void OnZoomChanged(
      const zoom::ZoomController::ZoomChangedEventData& data) override;

  void Load(const GURL& url);
  void Close();

  std::optional<GURL> expected_;
  bool shown_ = false;
  bool floating_ = false;
  bool floats_by_hand_ = false;
  std::unique_ptr<Views> views_;
  Media media_;
  gfx::ImageSkia media_artwork_;
  base::RepeatingClosureList on_media_;
  base::OnceClosureList on_gone_;
  base::ScopedObservation<zoom::ZoomController, zoom::ZoomObserver> zoom_{
      this};
  base::WeakPtrFactory<WebKitPage> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

// "Oublier ce site": `domain`'s cookies and data in the WebKit stores of
// `context` and its Spaces' `partitions`.
void ForgetWebKitSite(content::BrowserContext* context,
                      const std::vector<std::string>& partitions,
                      const std::string& domain);

}  // namespace bro::webkit

#endif  // BRO_BROWSER_WEBKIT_WEBKIT_PAGE_H_
