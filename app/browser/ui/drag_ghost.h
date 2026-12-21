#ifndef BRO_BROWSER_UI_DRAG_GHOST_H_
#define BRO_BROWSER_UI_DRAG_GHOST_H_

#include <memory>
#include <string>

#include "base/memory/raw_ptr.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/geometry/point.h"

namespace views {
class View;
class Widget;
}  // namespace views

namespace bro {

// The mockup's drag preview ("ghost"): a popover-like chip with the dragged
// tab's favicon and title, tilted by 1.5°, following the pointer over the
// page and outside the window, onto other screens. Click-through.
class DragGhost {
 public:
  // `anchor`: a view of the window the chip floats over.
  explicit DragGhost(views::View* anchor);
  DragGhost(const DragGhost&) = delete;
  DragGhost& operator=(const DragGhost&) = delete;
  ~DragGhost();

  // `point`: the pointer, in screen coordinates. Without a favicon, a letter
  // tile in `accent`. `new_window`: dropped there, the tab opens a new
  // window: the chip says so, in the accent. `below`: what is under the
  // pointer says where the tab goes; the chip leaves it in sight.
  void Show(const gfx::Point& point,
            const ui::ImageModel& favicon,
            const std::u16string& title,
            SkColor accent,
            bool dark,
            bool new_window = false,
            bool below = false);
  void Hide();

 private:
  class ContentsView;

  const raw_ptr<views::View> anchor_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<ContentsView> contents_ = nullptr;
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_DRAG_GHOST_H_
