#include "bro/browser/ui/dev_snapshot.h"

#include <optional>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/strings/string_number_conversions.h"
#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/thread_pool.h"
#include "cc/paint/display_item_list.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkCanvas.h"
#include "third_party/skia/include/core/SkImage.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/color_utils.h"
#include "ui/compositor/layer_solid_color.h"
#include "ui/compositor/paint_context.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/views/paint_info.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

// --bro-snapshot-scale=1 for a 1x image.
float Scale() {
  static const float scale = [] {
    int value = 2;
    base::StringToInt(base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                          "bro-snapshot-scale"),
                      &value);
    return static_cast<float>(value);
  }();
  return scale;
}

// Paints `view` as the root of its layer (or of the widget), at `offset`.
void PaintRoot(views::View* view, SkCanvas* canvas, const gfx::Vector2d& offset) {
  auto list = base::MakeRefCounted<cc::DisplayItemList>();
  ui::PaintContext root(list.get(), Scale(), gfx::Rect(view->size()),
                        /*is_pixel_canvas=*/false);
  ui::PaintContext context(root,
                           ui::PaintContext::CLONE_WITHOUT_INVALIDATION);
  view->Paint(views::PaintInfo::CreateRootPaintInfo(context, view->size()));
  list->Finalize();
  canvas->save();
  canvas->translate(offset.x() * Scale(), offset.y() * Scale());
  const float opacity = view->layer() ? view->layer()->GetTargetOpacity() : 1;
  if (opacity < 1) {
    canvas->saveLayerAlphaf(nullptr, opacity);
  }
  list->Raster(canvas);
  if (opacity < 1) {
    canvas->restore();
  }
  canvas->restore();
}

// Layered views are not painted with their parent: each is painted on its
// own, at its place, over what is under it.
void PaintTree(views::View* view,
               views::View* root,
               SkCanvas* canvas,
               const gfx::Vector2d& root_offset,
               bool is_root) {
  if (!view->GetVisible()) {
    return;
  }
  if (is_root || view->layer()) {
    gfx::Point origin;
    views::View::ConvertPointToTarget(view, root, &origin);
    const gfx::Vector2d offset = root_offset + origin.OffsetFromOrigin();
    // What is painted over what, when something is missing from the image.
    if (base::CommandLine::ForCurrentProcess()->HasSwitch(
            "bro-snapshot-layers")) {
      LOG(ERROR) << "Bro calque: " << view->GetClassName() << " "
                 << gfx::Rect(origin, view->size()).ToString()
                 << (view->layer() && view->layer()->AsSolidColor() ? " uni"
                                                                    : "");
    }
    if (!is_root &&
        !gfx::Rect(origin, view->size()).Intersects(root->GetLocalBounds())) {
      return;  // Out of the window (its canvas would have nothing to clip to).
    }
    if (const ui::LayerSolidColor* solid =
            view->layer() ? view->layer()->AsSolidColor() : nullptr) {
      // A layer-based background: the compositor fills it, views don't.
      SkPaint paint;
      paint.setAntiAlias(true);
      paint.setColor(solid->background_color());
      const gfx::RoundedCornersF radii = view->layer()->rounded_corner_radii();
      canvas->drawRoundRect(
          SkRect::MakeXYWH(offset.x() * Scale(), offset.y() * Scale(),
                           view->width() * Scale(), view->height() * Scale()),
          radii.upper_left() * Scale(), radii.upper_left() * Scale(), paint);
    } else {
      PaintRoot(view, canvas, offset);
    }
  }
  for (views::View* child : view->children()) {
    PaintTree(child, root, canvas, root_offset, false);
  }
}

}  // namespace

void SaveWidgetSnapshot(views::Widget* widget, const base::FilePath& path) {
  // Layout waits for the next frame, which never comes with the screen off.
  widget->LayoutRootViewIfNecessary();
  views::View* root = widget->GetRootView();
  const gfx::Rect screen = root->GetBoundsInScreen();
  SkBitmap bitmap;
  bitmap.allocN32Pixels(screen.width() * Scale(), screen.height() * Scale());
  SkCanvas canvas(bitmap);
  canvas.clear(SK_ColorTRANSPARENT);
  PaintTree(root, root, &canvas, gfx::Vector2d(), true);

  // Popups over it.
  for (views::Widget* child :
       views::Widget::GetAllChildWidgets(widget->GetNativeView())) {
    if (child == widget || !child->IsVisible() || !child->GetRootView()) {
      continue;
    }
    child->LayoutRootViewIfNecessary();
    // Painted apart, then laid over: a translucent popup clears its own
    // area ("src" blending), which must not punch through the window.
    const gfx::Rect bounds = child->GetRootView()->GetBoundsInScreen();
    SkBitmap popup;
    popup.allocN32Pixels(bounds.width() * Scale(), bounds.height() * Scale());
    SkCanvas popup_canvas(popup);
    popup_canvas.clear(SK_ColorTRANSPARENT);
    PaintTree(child->GetRootView(), child->GetRootView(), &popup_canvas,
              gfx::Vector2d(), true);
    const gfx::Vector2d offset = bounds.origin() - screen.origin();
    canvas.drawImage(popup.asImage(), offset.x() * Scale(),
                     offset.y() * Scale());
  }

  // The window's own material (vibrancy) is drawn by macOS: under what
  // views painted, a neutral gray (dark in the dark theme).
  SkBitmap flat;
  flat.allocN32Pixels(bitmap.width(), bitmap.height());
  SkCanvas flat_canvas(flat);
  const bool dark =
      widget->GetColorProvider() &&
      color_utils::IsDark(
          widget->GetColorProvider()->GetColor(ui::kColorWindowBackground));
  flat_canvas.clear(dark ? SkColorSetRGB(0x2A, 0x2B, 0x30)
                         : SkColorSetRGB(0xE4, 0xE5, 0xEA));
  flat_canvas.drawImage(bitmap.asImage(), 0, 0);
  std::optional<std::vector<uint8_t>> png =
      gfx::PNGCodec::EncodeBGRASkBitmap(flat, /*discard_transparency=*/true);
  if (!png) {
    return;
  }
  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock()},
      base::BindOnce(
          [](base::FilePath path, std::vector<uint8_t> png) {
            base::WriteFile(path, png);
          },
          path, std::move(*png)));
}

}  // namespace bro
