#ifndef BRO_BROWSER_UI_MCP_CONTROL_UI_H_
#define BRO_BROWSER_UI_MCP_CONTROL_UI_H_

#include <memory>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BrowserWindowInterface;

namespace bro {
class PopoverFrame;
}  // namespace bro

// What the user sees of an AI assistant acting in their pages
// (mcp_control.h): the question, then the sign. Both are Bro's own windows,
// out of the pages' and of the assistants' reach.
namespace bro::mcp {

// A card or pill over a Bro window, which it follows.
class WindowNote : public views::WidgetObserver {
 public:
  WindowNote(const WindowNote&) = delete;
  WindowNote& operator=(const WindowNote&) = delete;
  ~WindowNote() override;

  // Whether it shows over `window`.
  bool IsOn(BrowserWindowInterface* window) const;

  // views::WidgetObserver (the browser window):
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& new_bounds) override;
  void OnWidgetDestroying(views::Widget* widget) override;

 protected:
  explicit WindowNote(views::Widget* parent);

  void ShowFrame(std::unique_ptr<PopoverFrame> frame, const char* name);
  // Where it is in the window (screen coordinates).
  virtual gfx::Rect Place(const gfx::Rect& window,
                          const gfx::Size& size) const = 0;

 private:
  raw_ptr<views::Widget> parent_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<PopoverFrame> frame_ = nullptr;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
};

// "Laisser Claude agir dans vos pages ?", bottom right of the window: only a
// click on it answers. Gone with this object, without an answer.
class ConsentCard : public WindowNote {
 public:
  // Null when `window` can't hold it. `answer` runs at most once, later.
  static std::unique_ptr<ConsentCard> Show(
      BrowserWindowInterface* window,
      const std::u16string& client,
      base::OnceCallback<void(bool allowed)> answer);

 private:
  explicit ConsentCard(views::Widget* parent);
  gfx::Rect Place(const gfx::Rect& window,
                  const gfx::Size& size) const override;
};

// "Claude agit dans Bro", with "Arrêter": a dark pill at the bottom of the
// window an assistant may act in.
class ControlSign : public WindowNote {
 public:
  // Null when `window` can't hold it.
  static std::unique_ptr<ControlSign> Show(BrowserWindowInterface* window,
                                           const std::u16string& client,
                                           base::RepeatingClosure stop);

 private:
  explicit ControlSign(views::Widget* parent);
  gfx::Rect Place(const gfx::Rect& window,
                  const gfx::Size& size) const override;
};

// Bro's Dock icon bounces once, when another app is in front
// (mcp_control_mac.mm).
void CallUserAttention();

}  // namespace bro::mcp

#endif  // BRO_BROWSER_UI_MCP_CONTROL_UI_H_
