#ifndef BRO_BROWSER_UI_DROP_ZONE_OVERLAY_H_
#define BRO_BROWSER_UI_DROP_ZONE_OVERLAY_H_

#include <memory>
#include <string>

#include "base/memory/raw_ptr.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/geometry/rect.h"

namespace views {
class View;
class Widget;
}  // namespace views

namespace bro {

// While a sidebar row is dragged over the web zone (design: "Écrans clés",
// split and new window): the half where the page would go, tinted with the
// Space's color, and a label ("Ouvrir en split à droite", "Relâcher pour
// ouvrir dans une nouvelle fenêtre"). A click-through window over the page.
class DropZoneOverlay {
 public:
  // Shown above `anchor`'s window (looked up when shown: the sidebar is
  // built before it is in a window).
  explicit DropZoneOverlay(views::View* anchor);
  DropZoneOverlay(const DropZoneOverlay&) = delete;
  DropZoneOverlay& operator=(const DropZoneOverlay&) = delete;
  ~DropZoneOverlay();

  // In screen coordinates: `area` is the web zone, `highlight` the part
  // tinted (empty for none; the label is then centered in `area`).
  void Show(const gfx::Rect& area,
            const gfx::Rect& highlight,
            const std::u16string& label,
            SkColor accent,
            bool dark);
  void Hide();

 private:
  class ContentsView;

  const raw_ptr<views::View> anchor_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<ContentsView> contents_ = nullptr;
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_DROP_ZONE_OVERLAY_H_
