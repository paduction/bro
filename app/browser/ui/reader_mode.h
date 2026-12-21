#ifndef BRO_BROWSER_UI_READER_MODE_H_
#define BRO_BROWSER_UI_READER_MODE_H_

#include <string>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/button/button.h"

namespace bro {

class SpacesController;

// Bro's reading mode (⌃⌘R, Présentation › Mode lecture, the book in the
// address field, the command bar): the page's article alone, found by
// Readability, over the page in the same tab (//bro/reader/reader.js), with
// its text size, font, theme (kReaderPref), reading aloud and progress.
// Échap or the page leaving closes it; the page underneath stays as it was.
//
// Attached to a tab when it is first shown (ReaderButton): from then on, each
// page is checked for an article once it has loaded, while the tab is shown.
class ReaderMode : public content::WebContentsObserver,
                   public content::WebContentsUserData<ReaderMode> {
 public:
  // `contents`' reading mode, made on first use.
  static ReaderMode* Get(content::WebContents* contents);

  ReaderMode(const ReaderMode&) = delete;
  ReaderMode& operator=(const ReaderMode&) = delete;
  ~ReaderMode() override;

  // Whether the page has an article (Readability's isProbablyReaderable).
  bool readable() const { return readable_; }
  bool is_open() const { return open_; }

  // Shows the article in `accent` (the Space's), or a note when there is
  // none; Toggle() closes it when it shows.
  void Open(SkColor accent);
  void Close();
  void Toggle(SkColor accent);

  // Run when readable() or is_open() change.
  base::CallbackListSubscription RegisterOnChanged(base::RepeatingClosure cb);

 private:
  friend class content::WebContentsUserData<ReaderMode>;
  explicit ReaderMode(content::WebContents* contents);

  // content::WebContentsObserver:
  void PrimaryPageChanged(content::Page& page) override;
  void DOMContentLoaded(content::RenderFrameHost* frame) override;
  void DocumentOnLoadCompletedInPrimaryMainFrame() override;
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void OnVisibilityChanged(content::Visibility visibility) override;
  void OnDidAddMessageToConsole(
      content::RenderFrameHost* source_frame,
      blink::mojom::ConsoleMessageLevel log_level,
      const std::u16string& message,
      int32_t line_no,
      const std::u16string& source_id,
      const std::optional<std::u16string>& untrusted_stack_trace) override;

  // Checks the page for an article (now if shown, else once shown).
  void Detect();
  void DetectLater();
  void SetState(bool readable, bool open);
  // What reader.js said ("bro-reader:" and JSON).
  void OnReaderMessage(const std::string& json);

  bool readable_ = false;
  bool open_ = false;
  bool detect_when_shown_ = false;
  // Bumped with each page: late answers about the one before are dropped.
  int page_ = 0;
  base::RepeatingClosureList on_changed_;
  base::WeakPtrFactory<ReaderMode> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

// The book at the right of the address field, before the ad blocker's
// shield: shown when the page has an article, in the Space's color while the
// reading mode is on; a click opens or closes it.
class ReaderButton : public views::Button {
  METADATA_HEADER(ReaderButton, views::Button)

 public:
  static constexpr int kSize = 24;

  explicit ReaderButton(SpacesController* controller);
  ReaderButton(const ReaderButton&) = delete;
  ReaderButton& operator=(const ReaderButton&) = delete;
  ~ReaderButton() override;

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void OnPaintBackground(gfx::Canvas* canvas) override;
  void PaintButtonContents(gfx::Canvas* canvas) override;
  void OnThemeChanged() override;

 private:
  // Follows the shown tab.
  void Update();
  void Toggle();

  const raw_ptr<SpacesController> controller_;
  base::WeakPtr<content::WebContents> observed_;
  bool open_ = false;
  base::CallbackListSubscription controller_subscription_;
  base::CallbackListSubscription reader_subscription_;
  base::WeakPtrFactory<ReaderButton> weak_factory_{this};
};

// The reading mode of `controller`'s shown tab, in its Space's color
// (IDC_BRO_READER, the command bar).
void ToggleReaderMode(SpacesController* controller);
// Whether the shown tab has an article, or shows it.
bool CanReadActiveTab(SpacesController* controller);
bool IsReadingActiveTab(SpacesController* controller);

// Development aid: --bro-reader-test=ACTION:S;... (once per run): after S
// seconds, "open" opens the shown tab's reading mode, "close" closes it,
// "log" logs whether it has an article, shows it, and the saved settings.
void StartReaderTest(SpacesController* controller);

}  // namespace bro

#endif  // BRO_BROWSER_UI_READER_MODE_H_
