#ifndef BRO_BROWSER_UI_BRO_POPOVER_H_
#define BRO_BROWSER_UI_BRO_POPOVER_H_

#include <memory>
#include <optional>

#include "base/memory/raw_ptr.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace bro {

// The prototype's popover (docs/design/etape-2: --pop and --popsh), drawn
// by Bro around `contents`: the translucent material, radius `radius`, a
// 0.5 px ring and a 0 12px 36px shadow, in a transparent window whose OS
// shadow is off (macOS draws its own, different). The window is larger than
// the card by kShadowMargins.
class PopoverFrame : public views::View {
  METADATA_HEADER(PopoverFrame, views::View)

 public:
  // Room for the shadow around the card.
  static constexpr gfx::Insets kShadowMargins =
      gfx::Insets::TLBR(28, 40, 52, 40);

  // The prototype's toasts instead ("Bro est votre navigateur par
  // défaut"): a solid pill, 0 8px 24px oklch(0 0 0 / .22), no ring.
  struct Pill {
    SkColor fill;
  };

  PopoverFrame(std::unique_ptr<views::View> contents,
               int radius,
               const gfx::Insets& padding);
  PopoverFrame(std::unique_ptr<views::View> contents,
               int radius,
               const gfx::Insets& padding,
               Pill pill);
  ~PopoverFrame() override;

  views::View* contents() { return contents_; }
  // A small arrow on the card's left edge, its tip pointing left, centered
  // `y` px below the card's top (a tip's bubble, toward what it is about).
  void SetLeftArrow(std::optional<int> y);
  // The card's size (without the shadow margins) for `width` (0: the
  // contents' preferred width).
  gfx::Size CardSize(int width = 0) const;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;
  void OnPaint(gfx::Canvas* canvas) override;

 private:
  raw_ptr<views::View> contents_;
  int radius_;
  gfx::Insets padding_;
  std::optional<SkColor> pill_;
  std::optional<int> arrow_y_;
};

// A popover window over `parent` showing `frame`, its card at `card` (screen
// coordinates). `activatable`: it takes the focus (a menu, to close when it
// loses it).
std::unique_ptr<views::Widget> ShowPopover(views::Widget* parent,
                                           std::unique_ptr<PopoverFrame> frame,
                                           const gfx::Rect& card,
                                           bool activatable,
                                           const char* name);

// The window bounds for a card at `card`.
gfx::Rect PopoverWindowBounds(const gfx::Rect& card);

}  // namespace bro

#endif  // BRO_BROWSER_UI_BRO_POPOVER_H_
