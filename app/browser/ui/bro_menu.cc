#include "bro/browser/ui/bro_menu.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <utility>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/motion.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "third_party/skia/include/core/SkMatrix.h"
#include "third_party/skia/include/core/SkTileMode.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/label.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace bro {

namespace {

constexpr int kWidth = 256;
constexpr int kPadding = 5;
constexpr int kRadius = 10;
constexpr int kRowHeight = 28;
constexpr int kRowRadius = 6;
constexpr int kCellHeight = 40;
constexpr int kCellGap = 4;
constexpr int kColumns = 5;
// The main actions: icons alone, the first over the rows' icons.
constexpr int kActionWidth = 32;
constexpr int kActionHeight = 28;
// Popover background: oklch(0.985 0.003 260), dark 0.27. Opaque: the
// mockup's 0.97 relies on a backdrop blur that a popup window doesn't have.
constexpr SkColor kPopLight = SkColorSetRGB(0xF9, 0xFA, 0xFB);
constexpr SkColor kPopDark = SkColorSetRGB(0x26, 0x27, 0x2A);

struct Theme {
  bool dark = false;
  SkColor accent = SK_ColorTRANSPARENT;
  SkColor pop() const { return dark ? kPopDark : kPopLight; }
  SkColor fg() const { return dark ? tokens::kTextDark : tokens::kTextLight; }
  SkColor fg2() const {
    return dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;
  }
  SkColor fg3() const {
    return dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight;
  }
  SkColor hair() const { return dark ? tokens::kHairDark : tokens::kHairLight; }
  SkColor hover() const {
    return dark ? tokens::kHoverDark : tokens::kHoverLight;
  }
  // color-mix(in oklch, var(--accent) 16%, transparent)
  SkColor accent_hover() const { return SkColorSetA(accent, 0x29); }
};

void DrawText(gfx::Canvas* canvas,
              const std::u16string& text,
              const gfx::FontList& font,
              SkColor color,
              const gfx::Rect& rect,
              int align) {
  canvas->DrawStringRectWithFlags(
      text, font, color, rect,
      align | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

// A clickable row: hover and focus drawn as a rounded tint.
class RowButton : public views::Button {
  METADATA_HEADER(RowButton, views::Button)

 public:
  RowButton(PressedCallback callback, const Theme& theme, bool accent_hover)
      : views::Button(std::move(callback)),
        theme_(theme),
        accent_hover_(accent_hover) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetInstallFocusRingOnFocus(false);
  }

  void OnPaintBackground(gfx::Canvas* canvas) override {
    if (GetEnabled() && (GetState() == STATE_HOVERED ||
                         GetState() == STATE_PRESSED || HasFocus())) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(accent_hover_ ? theme_.accent_hover() : theme_.hover());
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRowRadius, flags);
    }
  }

  void OnFocus() override {
    views::Button::OnFocus();
    SchedulePaint();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    SchedulePaint();
  }

 protected:
  const Theme theme_;

 private:
  const bool accent_hover_;
};

BEGIN_METADATA(RowButton)
END_METADATA

class ItemRow;
// A row with BroMenu::Item::move dragged to `y` (its top, in the menu's
// panel), then dropped (or the drag canceled).
void DragRow(ItemRow* row, int y);
void DropRow(ItemRow* row, bool commit);

// Icon (or pastille), text, trailing shortcut.
class ItemRow : public RowButton {
  METADATA_HEADER(ItemRow, RowButton)

 public:
  // `text_x`: after the icon, or where it would be when no row of the page
  // has one.
  ItemRow(PressedCallback callback,
          const BroMenu::Item& item,
          int text_x,
          const Theme& theme)
      : RowButton(std::move(callback), theme, /*accent_hover=*/true),
        item_(item),
        text_x_(text_x) {
    SetEnabled(item.enabled);
    GetViewAccessibility().SetName(item.text);
    SetPreferredSize(gfx::Size(kWidth - 2 * kPadding, kRowHeight));
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const SkColor fg = GetEnabled() ? theme_.fg() : theme_.fg3();
    const gfx::RectF icon(8, (height() - 16) / 2.0f, 16, 16);
    if (!item_.image.IsEmpty()) {
      const gfx::ImageSkia image = item_.image.Rasterize(GetColorProvider());
      canvas->DrawImageInt(image, 0, 0, image.width(), image.height(),
                           icon.x(), icon.y(), icon.width(), icon.height(),
                           /*filter=*/true);
    } else if (item_.file) {
      PaintFileGlyph(canvas, gfx::RectF(icon.x() + 1, icon.y() - 1, 14, 18),
                     *item_.file, theme_.dark);
    } else if (item_.dot) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(*item_.dot);
      canvas->DrawCircle(icon.CenterPoint(), item_.dot_size / 2.0f, flags);
    } else if (!item_.emoji.empty()) {
      PaintEmoji(canvas, item_.emoji, gfx::FontList().DeriveWithSizeDelta(1),
                 icon.CenterPoint());
    } else if (item_.icon) {
      PaintIcon(canvas, *item_.icon, icon,
                GetEnabled() ? item_.icon_color.value_or(theme_.fg2())
                             : theme_.fg3());
    }
    const gfx::FontList font;
    const gfx::FontList small = font.DeriveWithSizeDelta(-2);
    int right = width() - 8;
    if (!item_.trailing.empty()) {
      const int w = gfx::GetStringWidth(item_.trailing, small);
      DrawText(canvas, item_.trailing, small, theme_.fg3(),
               gfx::Rect(right - w, 0, w, height()),
               gfx::Canvas::TEXT_ALIGN_RIGHT);
      right -= w + 8;
    }
    DrawText(canvas, item_.text, font, fg,
             gfx::Rect(text_x_, 0, right - text_x_, height()),
             gfx::Canvas::TEXT_ALIGN_LEFT);
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    press_point_ = event.location();
    return RowButton::OnMousePressed(event);
  }

  const BroMenu::Item& item() const { return item_; }
  int grab_y() const { return press_point_.y(); }

  // Lifted (dragged among its neighbors): tinted as under the pointer.
  void SetLifted(bool lifted) {
    if (lifted_ != lifted) {
      lifted_ = lifted;
      SchedulePaint();
    }
  }

  void OnPaintBackground(gfx::Canvas* canvas) override {
    if (!lifted_) {
      RowButton::OnPaintBackground(canvas);
      return;
    }
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(theme_.pop());
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRowRadius, flags);
    flags.setColor(theme_.accent_hover());
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRowRadius, flags);
  }

  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (moving_) {
      moving_ = false;
      DropRow(this, /*commit=*/true);
      return;
    }
    RowButton::OnMouseReleased(event);
  }

  void OnMouseCaptureLost() override {
    if (moving_) {
      moving_ = false;
      DropRow(this, /*commit=*/false);
    }
    RowButton::OnMouseCaptureLost();
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    if (item_.move && event.IsOnlyLeftMouseButton() &&
        (moving_ ||
         std::abs(event.location().y() - press_point_.y()) > 3)) {
      moving_ = true;
      SetState(STATE_NORMAL);
      DragRow(this, y() + event.location().y() - press_point_.y());
      return true;
    }
    if (!item_.drag || !event.IsOnlyLeftMouseButton() ||
        !ExceededDragThreshold(event.location() - press_point_)) {
      return RowButton::OnMouseDragged(event);
    }
    // The drag starts from the browser window (the menu closes under it).
    base::RepeatingClosure drag = item_.drag;
    SetState(STATE_NORMAL);
    drag.Run();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&BroMenu::Close));
    return true;
  }

 private:
  const BroMenu::Item item_;
  const int text_x_;
  gfx::Point press_point_;
  bool moving_ = false;
  bool lifted_ = false;
};

BEGIN_METADATA(ItemRow)
END_METADATA

class ActionButton;

// The main actions: their icons on the left, and on the right the name of the
// one under the pointer (or focused with the keyboard, or else in force).
class ActionLine : public views::View {
  METADATA_HEADER(ActionLine, views::View)

 public:
  explicit ActionLine(const Theme& theme) : theme_(theme) {
    SetPreferredSize(gfx::Size(kWidth - 2 * kPadding, kActionHeight));
  }

  // The action pointed at, if any.
  const ActionButton* Pointed() const;

  void Layout(PassKey) override {
    int x = 0;
    for (views::View* child : children()) {
      child->SetBounds(x, 0, kActionWidth, kActionHeight);
      x += kActionWidth;
    }
  }
  void OnPaint(gfx::Canvas* canvas) override;

 private:
  const Theme theme_;
};

BEGIN_METADATA(ActionLine)
END_METADATA

// One of them: its icon, in the accent when pointed at.
class ActionButton : public views::Button {
  METADATA_HEADER(ActionButton, views::Button)

 public:
  ActionButton(PressedCallback callback,
               const BroMenu::Item& item,
               const Theme& theme)
      : views::Button(std::move(callback)), item_(item), theme_(theme) {
    SetEnabled(item.enabled);
    GetViewAccessibility().SetName(item.text);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetInstallFocusRingOnFocus(false);
  }

  const BroMenu::Item& item() const { return item_; }
  bool hovered() const {
    return GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (!item_.icon) {
      return;
    }
    const auto* line = views::AsViewClass<ActionLine>(parent());
    const bool lit = item_.selected || (line && line->Pointed() == this);
    constexpr float kSize = 16;
    PaintIcon(canvas, *item_.icon,
              gfx::RectF((width() - kSize) / 2, (height() - kSize) / 2, kSize,
                         kSize),
              !GetEnabled() ? theme_.fg3()
              : lit         ? theme_.accent
                            : theme_.fg());
  }

  bool OnKeyPressed(const ui::KeyEvent& event) override {
    // Left comes as the menu's accelerator.
    if (event.key_code() == ui::VKEY_RIGHT) {
      if (parent()->children().back() != this && GetFocusManager()) {
        GetFocusManager()->AdvanceFocus(/*reverse=*/false);
      }
      return true;
    }
    return views::Button::OnKeyPressed(event);
  }

  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    RepaintLine();
  }
  void OnFocus() override {
    views::Button::OnFocus();
    RepaintLine();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    RepaintLine();
  }

 private:
  void RepaintLine() {
    if (parent()) {
      parent()->SchedulePaint();
    }
  }

  const BroMenu::Item item_;
  const Theme theme_;
};

BEGIN_METADATA(ActionButton)
END_METADATA

const ActionButton* ActionLine::Pointed() const {
  const ActionButton* focused = nullptr;
  for (const views::View* child : children()) {
    const auto* button = views::AsViewClass<ActionButton>(child);
    if (!button || !button->GetEnabled()) {
      continue;
    }
    if (button->hovered()) {
      return button;
    }
    if (button->HasFocus()) {
      focused = button;
    }
  }
  return focused;
}

void ActionLine::OnPaint(gfx::Canvas* canvas) {
  const ActionButton* named = Pointed();
  for (const views::View* child : children()) {
    const auto* button = views::AsViewClass<ActionButton>(child);
    if (!named && button && button->item().selected) {
      named = button;
    }
  }
  if (!named) {
    return;
  }
  const BroMenu::Item& item = named->item();
  const int x = children().size() * kActionWidth + 4;
  DrawText(canvas,
           item.trailing.empty() ? item.text
                                 : item.text + u"  " + item.trailing,
           gfx::FontList(), theme_.fg2(),
           gfx::Rect(x, 0, width() - x - 8, height()),
           gfx::Canvas::TEXT_ALIGN_RIGHT);
}

// "‹ Couleur": back to the previous page.
class BackRow : public RowButton {
  METADATA_HEADER(BackRow, RowButton)

 public:
  BackRow(PressedCallback callback, std::u16string title, const Theme& theme)
      : RowButton(std::move(callback), theme, /*accent_hover=*/false),
        title_(std::move(title)) {
    GetViewAccessibility().SetName(Tr(u"Retour"));
    SetPreferredSize(gfx::Size(kWidth - 2 * kPadding, kRowHeight));
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    PaintIcon(canvas, Icon::kBack, gfx::RectF(8, (height() - 16) / 2.0f, 16, 16),
              theme_.fg2());
    DrawText(canvas, title_,
             gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD),
             theme_.fg(), gfx::Rect(32, 0, width() - 40, height()),
             gfx::Canvas::TEXT_ALIGN_LEFT);
  }

 private:
  const std::u16string title_;
};

BEGIN_METADATA(BackRow)
END_METADATA

// A grid choice: a pastille ringed when selected, or an icon on a tinted
// background when selected.
class CellButton : public views::Button {
  METADATA_HEADER(CellButton, views::Button)

 public:
  CellButton(PressedCallback callback, const BroMenu::Cell& cell, const Theme& theme)
      : views::Button(std::move(callback)), cell_(cell), theme_(theme) {
    SetTooltipText(cell.tooltip);
    GetViewAccessibility().SetName(cell.tooltip);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetInstallFocusRingOnFocus(false);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (!cell_.dot && cell_.selected) {
      // color-mix(in oklch, var(--accent) 18%, transparent)
      flags.setColor(SkColorSetA(cell_.icon_color, 0x2E));
      canvas->DrawRoundRect(bounds, 8, flags);
    } else if (GetState() == STATE_HOVERED || HasFocus()) {
      flags.setColor(theme_.hover());
      canvas->DrawRoundRect(bounds, 8, flags);
    }
    const gfx::PointF center = bounds.CenterPoint();
    if (cell_.dot) {
      if (cell_.selected) {
        // box-shadow: 0 0 0 2px var(--pop), 0 0 0 3.5px <color>
        flags.setColor(*cell_.dot);
        canvas->DrawCircle(center, cell_.dot_size / 2.0f + 3.5f, flags);
        flags.setColor(SkColorSetA(theme_.pop(), 0xFF));
        canvas->DrawCircle(center, cell_.dot_size / 2.0f + 2, flags);
      }
      flags.setColor(*cell_.dot);
      if (cell_.dot_end) {
        const float r = cell_.dot_size / 2.0f;
        const SkPoint points[] = {SkPoint::Make(center.x() - r, center.y() - r),
                                  SkPoint::Make(center.x() + r, center.y() + r)};
        const SkColor4f colors[] = {SkColor4f::FromColor(*cell_.dot),
                                    SkColor4f::FromColor(*cell_.dot_end)};
        flags.setShader(cc::PaintShader::MakeLinearGradient(
            points, colors, nullptr, 2, SkTileMode::kClamp));
      }
      canvas->DrawCircle(center, cell_.dot_size / 2.0f, flags);
      flags.setShader(nullptr);
    } else if (cell_.icon) {
      PaintIcon(canvas, *cell_.icon,
                gfx::RectF(center.x() - 8, center.y() - 8, 16, 16),
                cell_.icon_color);
    } else {
      // "Pastille": the Space's dot.
      flags.setColor(cell_.icon_color);
      canvas->DrawCircle(center, 4, flags);
    }
  }

  void OnFocus() override {
    views::Button::OnFocus();
    SchedulePaint();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    SchedulePaint();
  }

  void OnMouseEntered(const ui::MouseEvent& event) override {
    views::Button::OnMouseEntered(event);
    SetHovered(true);
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    views::Button::OnMouseExited(event);
    SetHovered(false);
  }
  ~CellButton() override { SetHovered(false); }

 private:
  void SetHovered(bool hovered) {
    if (hovered_ != hovered && cell_.hover) {
      hovered_ = hovered;
      cell_.hover.Run(hovered);
    }
  }

  bool hovered_ = false;
  const BroMenu::Cell cell_;
  const Theme theme_;
};

BEGIN_METADATA(CellButton)
END_METADATA

// One display of the picker: an outlined rectangle with its number, and a
// label under it.
class ScreenButton : public views::Button {
  METADATA_HEADER(ScreenButton, views::Button)

 public:
  ScreenButton(PressedCallback callback, const BroMenu::Screen& screen, const Theme& theme)
      : views::Button(std::move(callback)), screen_(screen), theme_(theme) {
    label_ = Tr(screen.current ? u"Écran $1 · ici" : u"Écran $1",
                {base::NumberToString16(screen.number)});
    const std::u16string name =
        screen.current ? Tr(u"Écran actuel")
                       : Tr(u"Envoyer vers l'écran $1",
                            {base::NumberToString16(screen.number)});
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
    SetEnabled(!screen.current);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetInstallFocusRingOnFocus(false);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int label_width = gfx::GetStringWidth(label_, Small());
    return gfx::Size(std::max(screen_.size.width(), label_width),
                     screen_.size.height() + 6 + Small().GetHeight());
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const float alpha = screen_.current ? 0.5f : 1.0f;
    const SkColor stroke = screen_.current ? theme_.fg3() : theme_.fg2();
    const gfx::RectF rect((width() - screen_.size.width()) / 2.0f, 0,
                          screen_.size.width(), screen_.size.height());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (screen_.current) {
      flags.setColor(theme_.hover());
      canvas->DrawRoundRect(rect, 3, flags);
    } else if (GetState() == STATE_HOVERED || HasFocus()) {
      // color-mix(in oklch, var(--accent) 24%, transparent)
      flags.setColor(SkColorSetA(theme_.accent, 0x3D));
      canvas->DrawRoundRect(rect, 3, flags);
    }
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1.5f);
    flags.setColor(SkColorSetA(stroke, SkColorGetA(stroke) * alpha));
    gfx::RectF inset = rect;
    inset.Inset(0.75f);
    canvas->DrawRoundRect(inset, 2.25f, flags);
    DrawText(canvas, base::NumberToString16(screen_.number),
             gfx::FontList().DeriveWithSizeDelta(-1).DeriveWithWeight(
                 gfx::Font::Weight::SEMIBOLD),
             SkColorSetA(stroke, SkColorGetA(stroke) * alpha),
             gfx::ToEnclosingRect(rect), gfx::Canvas::TEXT_ALIGN_CENTER);
    DrawText(canvas, label_, Small(),
             SkColorSetA(theme_.fg2(), SkColorGetA(theme_.fg2()) * alpha),
             gfx::Rect(0, screen_.size.height() + 6, width(),
                       Small().GetHeight()),
             gfx::Canvas::TEXT_ALIGN_CENTER);
  }

  void OnFocus() override {
    views::Button::OnFocus();
    SchedulePaint();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    SchedulePaint();
  }

 private:
  static gfx::FontList Small() {
    return gfx::FontList().DeriveWithSizeDelta(-2);
  }

  const BroMenu::Screen screen_;
  const Theme theme_;
  std::u16string label_;
};

BEGIN_METADATA(ScreenButton)
END_METADATA

// height:1px; margin:5px 4px.
class Separator : public views::View {
  METADATA_HEADER(Separator, views::View)

 public:
  explicit Separator(SkColor color) : color_(color) {
    SetPreferredSize(gfx::Size(0, 11));
  }

  void OnPaint(gfx::Canvas* canvas) override {
    canvas->FillRect(gfx::Rect(4, 5, width() - 8, 1), color_);
  }

 private:
  const SkColor color_;
};

BEGIN_METADATA(Separator)
END_METADATA

class MenuContents;

// The single open menu.
class MenuHost : public views::WidgetObserver {
 public:
  static MenuHost& Get() {
    static base::NoDestructor<MenuHost> host;
    return *host;
  }

  void Show(views::Widget* parent,
            const gfx::Point& origin,
            bool align_right,
            BroMenu::PageFactory root,
            SkColor accent,
            bool dark,
            base::OnceClosure on_closed,
            bool above = false);
  void Close();
  bool ClosedJustNow() const {
    return base::TimeTicks::Now() - closed_at_ < base::Milliseconds(300);
  }
  bool IsShowing() const { return !!widget_; }

  // Page navigation.
  void Push(BroMenu::PageFactory page);
  void Pop();
  void Rebuild();
  // Closes, then runs `run`.
  void Run(base::RepeatingClosure run);

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  friend class base::NoDestructor<MenuHost>;
  MenuHost() = default;

  void Place();
  // The page's rows, laid out (they slide from one page to the next).
  std::vector<views::View*> ContentsRows();

  std::unique_ptr<views::Widget> widget_;
  raw_ptr<MenuContents> contents_ = nullptr;
  std::vector<BroMenu::PageFactory> stack_;
  Theme theme_;
  // Top-left corner, or top-right with align_right_; the bottom one with
  // above_.
  gfx::Point origin_;
  bool align_right_ = false;
  bool above_ = false;
  base::OnceClosure on_closed_;
  base::TimeTicks closed_at_;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
  base::WeakPtrFactory<MenuHost> weak_factory_{this};
};

// The color wheel (BroMenu::HueRing): 168 px, padding 12px 0 14px; the ring
// 20 px thick, its knob 16 px on a 74 px radius, the center's disc 72 px
// around the color's 30 px.
class HueRingView : public views::View {
  METADATA_HEADER(HueRingView, views::View)

 public:
  static constexpr int kSize = 168;
  static constexpr int kTop = 12;
  // Less the separator's own 5 px.
  static constexpr int kBottom = 9;

  HueRingView(const BroMenu::HueRing& ring, const Theme& theme)
      : ring_(ring), hue_(ring.hue), theme_(theme) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetRole(ax::mojom::Role::kSlider);
    GetViewAccessibility().SetName(Tr(u"Couleur"));
    SetPreferredSize(gfx::Size(kWidth - 2 * kPadding, kTop + kSize + kBottom));
  }

  // The arrow keys: the neighbor dot.
  void Step(bool forward) {
    if (ring_.ticks.empty()) {
      return;
    }
    std::vector<int> ticks = ring_.ticks;
    std::ranges::sort(ticks);
    int hue = hue_ >= 360 ? ticks.front() : hue_;
    if (forward) {
      const auto next = std::ranges::upper_bound(ticks, hue);
      hue = next == ticks.end() ? ticks.front() : *next;
    } else {
      const auto previous = std::ranges::lower_bound(ticks, hue);
      hue = previous == ticks.begin() ? ticks.back() : *std::prev(previous);
    }
    hue_ = hue;
    SchedulePaint();
    if (ring_.pick) {
      ring_.pick.Run(hue_);
    }
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::PointF center = Center();
    cc::PaintFlags flags;
    flags.setAntiAlias(true);

    // conic-gradient(oklch(0.62 0.17 0), … 360deg): every 10°, from the top
    // clockwise.
    std::array<SkColor4f, 37> colors;
    std::array<SkScalar, 37> positions;
    for (size_t i = 0; i < colors.size(); ++i) {
      colors[i] = SkColor4f::FromColor(ring_.color.Run((i * 10) % 360));
      positions[i] = i / 36.0f;
    }
    SkMatrix rotate;
    rotate.setRotate(-90 + ring_.rotation, center.x(), center.y());
    flags.setShader(cc::PaintShader::MakeSweepGradient(
        center.x(), center.y(), colors.data(), positions.data(),
        colors.size(), SkTileMode::kClamp, 0, 360, SkGradient::Interpolation(),
        0, &rotate));
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(kOuter - kInner);
    canvas->DrawCircle(center, (kOuter + kInner) / 2, flags);
    flags.setShader(nullptr);
    flags.setStyle(cc::PaintFlags::kFill_Style);

    // The design system's hues.
    flags.setColor(SkColorSetA(SK_ColorWHITE, 0xD9));
    for (int tick : ring_.ticks) {
      canvas->DrawCircle(OnRing(tick), 2, flags);
    }

    if (hue_ < 360) {
      // The knob: the color in a white ring, shadowed.
      const gfx::PointF knob = OnRing(hue_);
      flags.setColor(SkColorSetARGB(0x1A, 0, 0, 0));
      canvas->DrawCircle(knob + gfx::Vector2dF(0, 1), 12, flags);
      flags.setColor(SkColorSetARGB(0x24, 0, 0, 0));
      canvas->DrawCircle(knob + gfx::Vector2dF(0, 0.5f), 11.5f, flags);
      flags.setColor(SK_ColorWHITE);
      canvas->DrawCircle(knob, 11, flags);
      flags.setColor(ring_.color.Run(hue_));
      canvas->DrawCircle(knob, 8, flags);
    }

    // The center: the color on what it tints.
    flags.setColor(ring_.center.Run(hue_));
    canvas->DrawCircle(center, 36, flags);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(theme_.hair());
    canvas->DrawCircle(center, 35.5f, flags);
    flags.setStyle(cc::PaintFlags::kFill_Style);
    flags.setColor(SkColorSetARGB(0x22, 0, 0, 0));
    canvas->DrawCircle(center + gfx::Vector2dF(0, 0.75f), 15.5f, flags);
    flags.setColor(ring_.color.Run(hue_));
    canvas->DrawCircle(center, 15, flags);

    if (HasFocus()) {
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(2);
      flags.setColor(SkColorSetA(theme_.accent, 0x99));
      canvas->DrawCircle(center, kOuter + 3, flags);
    }
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (!event.IsOnlyLeftMouseButton()) {
      return false;
    }
    Follow(event.location());
    return true;
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    Follow(event.location());
    return true;
  }

  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (!ring_.pick) {
      return;
    }
    // The menu is rebuilt for the new hue: not from inside this view's own
    // event.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::RepeatingCallback<void(int)> pick, int hue) {
                         pick.Run(hue);
                         MenuHost::Get().Rebuild();
                       },
                       ring_.pick, hue_));
  }

  bool OnKeyPressed(const ui::KeyEvent& event) override {
    if (event.key_code() == ui::VKEY_RIGHT) {
      Step(/*forward=*/true);
      return true;
    }
    // In a menu, its accelerator gets it first.
    if (event.key_code() == ui::VKEY_LEFT) {
      Step(/*forward=*/false);
      return true;
    }
    return false;
  }

  void OnFocus() override {
    views::View::OnFocus();
    SchedulePaint();
  }
  void OnBlur() override {
    views::View::OnBlur();
    SchedulePaint();
  }

 private:
  static constexpr float kOuter = 84;
  static constexpr float kInner = 63.5f;
  static constexpr float kKnobRadius = 74;
  // How close to a design system hue the knob snaps to it.
  static constexpr int kSnap = 7;

  gfx::PointF Center() const {
    return gfx::PointF(width() / 2.0f, kTop + kSize / 2.0f);
  }

  gfx::PointF OnRing(int hue) const {
    const double radians = (hue + ring_.rotation) * M_PI / 180;
    const gfx::PointF center = Center();
    return gfx::PointF(center.x() + kKnobRadius * std::sin(radians),
                       center.y() - kKnobRadius * std::cos(radians));
  }

  void Follow(const gfx::Point& point) {
    const gfx::PointF center = Center();
    const double dx = point.x() - center.x();
    const double dy = point.y() - center.y();
    double angle = std::atan2(dx, -dy) * 180 / M_PI - ring_.rotation;
    angle = std::fmod(std::fmod(angle, 360) + 360, 360);
    int hue = static_cast<int>(std::lround(angle)) % 360;
    for (int tick : ring_.ticks) {
      const int distance = std::abs(((hue - tick + 540) % 360) - 180);
      if (distance < kSnap) {
        hue = tick;
        break;
      }
    }
    if (hue == hue_) {
      return;
    }
    hue_ = hue;
    SchedulePaint();
    if (ring_.preview) {
      ring_.preview.Run(hue_);
    }
  }

  const BroMenu::HueRing ring_;
  int hue_;
  const Theme theme_;
};

BEGIN_METADATA(HueRingView)
END_METADATA

// BroMenu::TintPad. Pressed anywhere, the disc brings its large knob there;
// the small one follows, as far as it was, and moves alone when dragged.
class TintPadView : public views::View {
  METADATA_HEADER(TintPadView, views::View)

 public:
  TintPadView(const BroMenu::TintPad& pad, const Theme& theme)
      : pad_(pad), tint_(pad.tint), theme_(theme) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetRole(ax::mojom::Role::kSlider);
    GetViewAccessibility().SetName(Tr(u"Couleur"));
    SetPreferredSize(
        gfx::Size(kWidth - 2 * kPadding, kTop + 2 * kRadius + kBottom));
  }

  // The arrow keys: both colors turn.
  void Turn(bool forward) {
    grabbed_ = tint_;
    end_grabbed_ = false;
    MoveTo(((tint_.hue >= 360 ? 0 : tint_.hue) + (forward ? 12 : 348)) % 360,
           tint_.strength);
    pad_.pick.Run(tint_);
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::PointF center = Center();
    cc::PaintFlags flags;
    flags.setAntiAlias(true);

    // The hues around, then the middle fading into them.
    std::array<SkColor4f, 37> colors;
    std::array<SkScalar, 37> positions;
    for (size_t i = 0; i < colors.size(); ++i) {
      colors[i] = SkColor4f::FromColor(spaces::AccentColor((i * 10) % 360));
      positions[i] = i / 36.0f;
    }
    SkMatrix rotate;
    rotate.setRotate(-90 + kRotation, center.x(), center.y());
    flags.setShader(cc::PaintShader::MakeSweepGradient(
        center.x(), center.y(), colors.data(), positions.data(), colors.size(),
        SkTileMode::kClamp, 0, 360, SkGradient::Interpolation(), 0, &rotate));
    canvas->DrawCircle(center, kRadius, flags);
    const SkColor4f fade[] = {
        SkColor4f::FromColor(pad_.middle),
        SkColor4f::FromColor(SkColorSetA(pad_.middle, 0xB8)),
        SkColor4f::FromColor(SkColorSetA(pad_.middle, 0x30))};
    const SkScalar at[] = {0, 0.5f, 1};
    flags.setShader(cc::PaintShader::MakeRadialGradient(
        gfx::PointFToSkPoint(center), kRadius, fade, at, std::size(fade),
        SkTileMode::kClamp));
    // Over the hues' smoothed edge too.
    canvas->DrawCircle(center, kRadius, flags);
    flags.setShader(nullptr);

    const gfx::PointF start = At(tint_.hue, tint_.strength);
    const gfx::PointF end = At(tint_.end_hue, tint_.end_strength);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1.5f);
    flags.setColor(SkColorSetA(SK_ColorWHITE, 0xCC));
    canvas->DrawLine(start, end, flags);
    flags.setStyle(cc::PaintFlags::kFill_Style);

    // The color in a white ring, shadowed.
    auto draw_knob = [&](const gfx::PointF& knob, int hue, float radius) {
      flags.setColor(SkColorSetARGB(0x1A, 0, 0, 0));
      canvas->DrawCircle(knob + gfx::Vector2dF(0, 1), radius + 1, flags);
      flags.setColor(SkColorSetARGB(0x24, 0, 0, 0));
      canvas->DrawCircle(knob + gfx::Vector2dF(0, 0.5f), radius + 0.5f, flags);
      flags.setColor(SK_ColorWHITE);
      canvas->DrawCircle(knob, radius, flags);
      flags.setColor(spaces::AccentColor(hue));
      canvas->DrawCircle(knob, radius - 2.5f, flags);
    };
    draw_knob(start, tint_.hue, kKnob);
    draw_knob(end, tint_.end_hue, kEndKnob);

    if (HasFocus()) {
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(2);
      flags.setColor(SkColorSetA(theme_.accent, 0x99));
      canvas->DrawCircle(center, kRadius + 3, flags);
    }
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    const gfx::PointF point(event.location());
    if (!event.IsOnlyLeftMouseButton() ||
        (point - Center()).Length() > kRadius + 4) {
      return false;
    }
    const gfx::PointF start = At(tint_.hue, tint_.strength);
    const gfx::PointF end = At(tint_.end_hue, tint_.end_strength);
    const float to_start = (point - start).Length();
    const float to_end = (point - end).Length();
    end_grabbed_ = to_end <= kEndKnob + 4 && to_end < to_start;
    grabbed_ = tint_;
    // Taken by its side, a knob doesn't jump under the pointer.
    grab_ = end_grabbed_              ? end - point
            : to_start <= kKnob + 2 ? start - point
                                      : gfx::Vector2dF();
    Follow(point);
    return true;
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    Follow(gfx::PointF(event.location()));
    return true;
  }

  void OnMouseReleased(const ui::MouseEvent& event) override {
    KeepApart();
    // The menu is rebuilt for the new tint: not from inside this view's own
    // event.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::RepeatingCallback<void(const spaces::SpaceTint&)> pick,
               spaces::SpaceTint tint) {
              pick.Run(tint);
              MenuHost::Get().Rebuild();
            },
            pad_.pick, tint_));
  }

  bool OnKeyPressed(const ui::KeyEvent& event) override {
    if (event.key_code() == ui::VKEY_RIGHT) {
      Turn(/*forward=*/true);
      return true;
    }
    return false;
  }

  void OnFocus() override {
    views::View::OnFocus();
    SchedulePaint();
  }
  void OnBlur() override {
    views::View::OnBlur();
    SchedulePaint();
  }

 private:
  static constexpr int kRadius = 92;
  static constexpr int kTop = 8;
  static constexpr int kBottom = 12;
  static constexpr float kKnob = 12;
  static constexpr float kEndKnob = 8;
  // Where a knob is at the strongest: inside the disc.
  static constexpr float kReach = kRadius - 15;
  // Red at the top.
  static constexpr int kRotation = -25;

  gfx::PointF Center() const {
    return gfx::PointF(width() / 2.0f, kTop + kRadius);
  }

  // A neutral has no hue: the middle.
  gfx::PointF At(int hue, int strength) const {
    const double radians = (hue + kRotation) * M_PI / 180;
    const float reach =
        hue >= 360 ? 0 : kReach * strength / spaces::SpaceTint::kMaxStrength;
    return Center() + gfx::Vector2dF(reach * std::sin(radians),
                                     -reach * std::cos(radians));
  }

  void Follow(const gfx::PointF& pointer) {
    const gfx::Vector2dF from_center = pointer + grab_ - Center();
    const int strength = std::clamp(
        static_cast<int>(std::lround(from_center.Length() / kReach *
                                     spaces::SpaceTint::kMaxStrength)),
        0, spaces::SpaceTint::kMaxStrength);
    int hue = end_grabbed_ ? tint_.end_hue : tint_.hue;
    if (from_center.Length() >= 2 || hue >= 360) {
      const double angle =
          std::atan2(from_center.x(), -from_center.y()) * 180 / M_PI;
      hue = (static_cast<int>(std::lround(angle)) - kRotation + 720) % 360;
    }
    MoveTo(hue, strength);
  }

  // The grabbed knob.
  void MoveTo(int hue, int strength) {
    spaces::SpaceTint tint = tint_;
    if (end_grabbed_) {
      tint.end_hue = hue;
      tint.end_strength = strength;
    } else {
      tint.hue = hue;
      tint.strength = strength;
      const bool neutral = grabbed_.hue >= 360;
      tint.end_hue = neutral
                         ? spaces::CompanionHue(hue)
                         : (hue + grabbed_.end_hue - grabbed_.hue + 360) % 360;
      tint.end_strength =
          std::clamp(strength + grabbed_.end_strength - grabbed_.strength, 0,
                     spaces::SpaceTint::kMaxStrength);
    }
    // The small knob of a neutral has no color of its own.
    if (tint == tint_ || tint.hue >= 360) {
      return;
    }
    tint_ = tint;
    SchedulePaint();
    pad_.preview.Run(tint_);
  }

  // One knob over the other (a single color): the small one steps aside, to
  // stay within reach.
  void KeepApart() {
    const float apart =
        (At(tint_.hue, tint_.strength) - At(tint_.end_hue, tint_.end_strength))
            .Length();
    if (apart >= kKnob || tint_.hue >= 360) {
      return;
    }
    static constexpr int kStep =
        kKnob / kReach * spaces::SpaceTint::kMaxStrength + 1;
    tint_.end_hue = tint_.hue;
    tint_.end_strength = tint_.strength >= 2 * kStep ? tint_.strength - kStep
                                                     : tint_.strength + kStep;
    SchedulePaint();
  }

  const BroMenu::TintPad pad_;
  spaces::SpaceTint tint_;
  // As they were when a knob was grabbed, which one, and from where.
  spaces::SpaceTint grabbed_;
  bool end_grabbed_ = false;
  gfx::Vector2dF grab_;
  const Theme theme_;
};

BEGIN_METADATA(TintPadView)
END_METADATA

// The menu's panel: the current page's rows, stacked.
class MenuContents : public views::View {
  METADATA_HEADER(MenuContents, views::View)

 public:
  explicit MenuContents(const Theme& theme) : theme_(theme) {
    AddAccelerator(ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE));
    AddAccelerator(ui::Accelerator(ui::VKEY_DOWN, ui::EF_NONE));
    AddAccelerator(ui::Accelerator(ui::VKEY_UP, ui::EF_NONE));
    AddAccelerator(ui::Accelerator(ui::VKEY_LEFT, ui::EF_NONE));
  }

  void SetPage(const BroMenu::Page& page, bool can_go_back) {
    dragged_ = nullptr;
    movable_.clear();
    actions_ = nullptr;
    RemoveAllChildViews();
    MenuHost& host = MenuHost::Get();
    if (!page.title.empty() && can_go_back) {
      Add(std::make_unique<BackRow>(
          base::BindRepeating(&MenuHost::Pop, base::Unretained(&host)),
          page.title, theme_));
    }
    if (!page.text.empty()) {
      auto label = std::make_unique<views::Label>(page.text);
      label->SetMultiLine(true);
      label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      label->SetEnabledColor(theme_.fg2());
      label->SetAutoColorReadabilityEnabled(false);
      label->SetSubpixelRenderingEnabled(false);
      label->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 8)));
      label->SizeToFit(kWidth - 2 * kPadding);
      Add(std::move(label));
    }
    // 256 px, or wider for a long row (the mockup's labels overflow it in
    // SF Pro at 13 px).
    width_ = kWidth;
    const gfx::FontList font;
    const gfx::FontList small = font.DeriveWithSizeDelta(-2);
    // Without icons, the rows' text lines up with the page's text.
    const bool icons = std::ranges::any_of(page.items, [](const auto& item) {
      return item.icon || item.dot || item.file || !item.emoji.empty() ||
             !item.image.IsEmpty();
    });
    const int text_x = icons ? 34 : 8;
    for (const BroMenu::Item& item : page.items) {
      int needed =
          2 * kPadding + text_x + gfx::GetStringWidth(item.text, font) + 8;
      if (!item.trailing.empty()) {
        needed += 8 + gfx::GetStringWidth(item.trailing, small);
      }
      width_ = std::clamp(needed, width_, 400);
    }
    if (!page.actions.empty()) {
      auto line = std::make_unique<ActionLine>(theme_);
      for (const BroMenu::Item& item : page.actions) {
        line->AddChildView(std::make_unique<ActionButton>(
            item.page ? base::BindRepeating(&MenuHost::Push,
                                            base::Unretained(&host), item.page)
                      : base::BindRepeating(&MenuHost::Run,
                                            base::Unretained(&host), item.run),
            item, theme_));
      }
      actions_ = Add(std::move(line));
      if (!page.items.empty()) {
        Add(MakeSeparator());
      }
    }
    // Under the main actions, already set apart.
    const views::View* top = actions_ ? children().back() : nullptr;
    for (const BroMenu::Item& item : page.items) {
      if (item.separator_before && !children().empty() &&
          children().back() != top) {
        Add(MakeSeparator());
      }
      if (!item.section.empty()) {
        Add(MakeSectionTitle(item.section, /*above=*/children().empty()           ? 6
                                   : children().back() == top ? 1
                                                              : 10));
      }
      views::Button::PressedCallback callback =
          item.page ? base::BindRepeating(&MenuHost::Push,
                                          base::Unretained(&host), item.page)
                    : base::BindRepeating(&MenuHost::Run,
                                          base::Unretained(&host), item.run);
      auto* row = Add(
          std::make_unique<ItemRow>(std::move(callback), item, text_x, theme_));
      if (item.move) {
        movable_.push_back(row);
      }
    }
    if (!page.cells.empty()) {
      auto grid = std::make_unique<views::View>();
      for (const BroMenu::Cell& cell : page.cells) {
        grid->AddChildView(std::make_unique<CellButton>(
            base::BindRepeating(
                [](base::RepeatingClosure pick) {
                  pick.Run();
                  MenuHost::Get().Rebuild();
                },
                cell.pick),
            cell, theme_));
      }
      const int rows = (page.cells.size() + kColumns - 1) / kColumns;
      grid->SetPreferredSize(gfx::Size(
          kWidth - 2 * kPadding,
          10 + rows * kCellHeight + (rows - 1) * kCellGap));
      grid_ = Add(std::move(grid));
    } else {
      grid_ = nullptr;
    }
    if (page.tint) {
      Add(std::make_unique<TintPadView>(*page.tint, theme_));
    }
    for (size_t i = 0; i < page.footer.size(); ++i) {
      const BroMenu::Item& item = page.footer[i];
      if (i == 0 && !children().empty()) {
        Add(MakeSeparator());
      }
      // Like the cells, they keep the menu open, rebuilt.
      Add(std::make_unique<ItemRow>(
          base::BindRepeating(
              [](base::RepeatingClosure run) {
                if (run) {
                  run.Run();
                }
                MenuHost::Get().Rebuild();
              },
              item.run),
          item, /*text_x=*/34, theme_));
    }
    if (!page.screens.empty()) {
      if (!children().empty()) {
        Add(MakeSeparator());
      }
      Add(MakeSectionTitle(Tr(u"Envoyer vers"), /*above=*/6));
      auto row = std::make_unique<views::View>();
      int height = 0;
      for (const BroMenu::Screen& screen : page.screens) {
        auto* button = row->AddChildView(std::make_unique<ScreenButton>(
            base::BindRepeating(&MenuHost::Run, base::Unretained(&host),
                                screen.run),
            screen, theme_));
        height = std::max(height, button->GetPreferredSize().height());
      }
      row->SetPreferredSize(gfx::Size(kWidth - 2 * kPadding, height + 18));
      screens_ = Add(std::move(row));
    } else {
      screens_ = nullptr;
    }
  }

  int ContentWidth() const { return width_; }

  // A movable row dragged (DragRow): the others make room where it would
  // go; it follows the pointer, over them.
  void DragRow(ItemRow* row, int y) {
    const auto it = std::ranges::find(movable_, row);
    if (it == movable_.end()) {
      return;
    }
    if (dragged_ != row) {
      dragged_ = row;
      drag_from_ = static_cast<size_t>(it - movable_.begin());
      row->SetPaintToLayer();
      row->layer()->SetFillsBoundsOpaquely(false);
      row->SetLifted(true);
    }
    drag_y_ = y;
    InvalidateLayout();
  }

  void DropRow(ItemRow* row, bool commit) {
    if (dragged_ != row) {
      return;
    }
    const size_t from = drag_from_;
    const size_t to = drag_to_;
    dragged_ = nullptr;
    row->SetLifted(false);
    row->DestroyLayer();
    InvalidateLayout();
    if (!commit || from == to) {
      return;
    }
    // Not from inside the row's own event: it is rebuilt.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::RepeatingCallback<void(size_t)> move,
                          size_t to) {
                         move.Run(to);
                         MenuHost::Get().Rebuild();
                       },
                       row->item().move, to));
  }

  int ContentHeight() const {
    int height = 2 * kPadding;
    for (const views::View* child : children()) {
      height += child->GetPreferredSize().height();
    }
    return height;
  }

  void Layout(PassKey) override {
    int y = kPadding;
    for (views::View* child : children()) {
      const int h = child->GetPreferredSize().height();
      child->SetBounds(kPadding, y, width() - 2 * kPadding, h);
      y += h;
    }
    LayOutDrag();
    if (grid_) {
      const int cell_width =
          (grid_->width() - 8 - (kColumns - 1) * kCellGap) / kColumns;
      int i = 0;
      for (views::View* cell : grid_->children()) {
        cell->SetBounds(4 + (i % kColumns) * (cell_width + kCellGap),
                        6 + (i / kColumns) * (kCellHeight + kCellGap),
                        cell_width, kCellHeight);
        ++i;
      }
    }
    if (screens_) {
      // Centered, bottom-aligned, 10 px apart (padding 8px 8px 10px).
      int total = -10;
      for (views::View* screen : screens_->children()) {
        total += screen->GetPreferredSize().width() + 10;
      }
      int x = (screens_->width() - total) / 2;
      for (views::View* screen : screens_->children()) {
        const gfx::Size size = screen->GetPreferredSize();
        screen->SetBounds(x, screens_->height() - 10 - size.height(),
                          size.width(), size.height());
        x += size.width() + 10;
      }
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(theme_.pop());
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadius, flags);
    // box-shadow's 0.5px ring.
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(theme_.dark ? SkColorSetARGB(0x1F, 0xFF, 0xFF, 0xFF)
                               : SkColorSetARGB(0x24, 0, 0, 0));
    gfx::RectF ring(GetLocalBounds());
    ring.Inset(0.5f);
    canvas->DrawRoundRect(ring, kRadius - 0.5f, flags);
  }

  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    switch (accelerator.key_code()) {
      case ui::VKEY_ESCAPE:
        MenuHost::Get().Close();
        return true;
      case ui::VKEY_LEFT:
        // The colors turn back; elsewhere, back to the previous page.
        if (TintPadView* pad = views::AsViewClass<TintPadView>(
                GetFocusManager() ? GetFocusManager()->GetFocusedView()
                                  : nullptr)) {
          pad->Turn(/*forward=*/false);
          return true;
        }
        // Along the main actions.
        if (views::View* tile = FocusedAction();
            tile && tile != actions_->children().front()) {
          GetFocusManager()->AdvanceFocus(/*reverse=*/true);
          return true;
        }
        MenuHost::Get().Pop();
        return true;
      case ui::VKEY_DOWN:
      case ui::VKEY_UP:
        if (views::FocusManager* focus = GetFocusManager()) {
          // The main actions are one line: down leaves it.
          if (FocusedAction() && accelerator.key_code() == ui::VKEY_DOWN) {
            actions_->children().back()->RequestFocus();
          }
          focus->AdvanceFocus(accelerator.key_code() == ui::VKEY_UP);
        }
        return true;
      default:
        return false;
    }
  }

  // The main action that has the focus, if any.
  views::View* FocusedAction() {
    views::View* focused =
        GetFocusManager() ? GetFocusManager()->GetFocusedView() : nullptr;
    return actions_ && focused && focused->parent() == actions_ ? focused
                                                                : nullptr;
  }

  void FocusFirst() {
    for (views::View* child : children()) {
      if (child->IsFocusable()) {
        child->RequestFocus();
        return;
      }
    }
  }

  // While a row is dragged: the movable rows' places, in order, filled by
  // the others with a gap where it would go; it sits under the pointer.
  void LayOutDrag() {
    if (!dragged_ || movable_.empty()) {
      return;
    }
    std::vector<int> slots;
    for (views::View* row : movable_) {
      slots.push_back(row->y());
    }
    const int top = slots.front();
    const int bottom = slots.back();
    const int y = std::clamp(drag_y_, top, bottom);
    drag_to_ = 0;
    for (size_t i = 0; i < slots.size(); ++i) {
      if (std::abs(slots[i] - y) < std::abs(slots[drag_to_] - y)) {
        drag_to_ = i;
      }
    }
    size_t slot = 0;
    for (size_t i = 0; i < movable_.size(); ++i) {
      if (movable_[i] == dragged_) {
        continue;
      }
      if (slot == drag_to_) {
        ++slot;
      }
      movable_[i]->SetY(slots[slot++]);
    }
    dragged_->SetY(y);
  }

 private:
  std::vector<raw_ptr<ItemRow, VectorExperimental>> movable_;
  raw_ptr<ItemRow> dragged_ = nullptr;
  size_t drag_from_ = 0;
  size_t drag_to_ = 0;
  int drag_y_ = 0;
  std::unique_ptr<views::View> MakeSeparator() {
    return std::make_unique<Separator>(theme_.hair());
  }

  // A group's small title; a little more room above it after other rows.
  std::unique_ptr<views::View> MakeSectionTitle(const std::u16string& text,
                                                int above) {
    auto title = std::make_unique<views::Label>(text);
    title->SetFontList(gfx::FontList().DeriveWithSizeDelta(-2).DeriveWithWeight(
        gfx::Font::Weight::SEMIBOLD));
    title->SetEnabledColor(theme_.fg3());
    title->SetAutoColorReadabilityEnabled(false);
    title->SetSubpixelRenderingEnabled(false);
    title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title->SetBorder(
        views::CreateEmptyBorder(gfx::Insets::TLBR(above, 8, 2, 8)));
    return title;
  }

  template <typename T>
  T* Add(std::unique_ptr<T> view) {
    return AddChildView(std::move(view));
  }

  const Theme theme_;
  int width_ = kWidth;
  raw_ptr<views::View> actions_ = nullptr;
  raw_ptr<views::View> grid_ = nullptr;
  raw_ptr<views::View> screens_ = nullptr;
};

BEGIN_METADATA(MenuContents)
END_METADATA

void DragRow(ItemRow* row, int y) {
  if (auto* contents = views::AsViewClass<MenuContents>(row->parent())) {
    contents->DragRow(row, y);
  }
}

void DropRow(ItemRow* row, bool commit) {
  if (auto* contents = views::AsViewClass<MenuContents>(row->parent())) {
    contents->DropRow(row, commit);
  }
}

void MenuHost::Show(views::Widget* parent,
                    const gfx::Point& origin,
                    bool align_right,
                    BroMenu::PageFactory root,
                    SkColor accent,
                    bool dark,
                    base::OnceClosure on_closed,
                    bool above) {
  Close();
  on_closed_ = std::move(on_closed);
  theme_ = {dark, accent};
  origin_ = origin;
  align_right_ = align_right;
  above_ = above;
  stack_ = {std::move(root)};

  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_POPUP);
  params.parent = parent->GetNativeView();
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.shadow_type = views::Widget::InitParams::ShadowType::kDrop;
  params.rounded_corners = gfx::RoundedCornersF(kRadius);
  params.activatable = views::Widget::InitParams::Activatable::kYes;
  params.name = "BroMenu";
  params.bounds = gfx::Rect(origin, gfx::Size(kWidth, kRowHeight));
  widget_ = std::make_unique<views::Widget>();
  widget_->Init(std::move(params));
  contents_ = widget_->SetContentsView(std::make_unique<MenuContents>(theme_));
  contents_->SetPaintToLayer();
  contents_->layer()->SetFillsBoundsOpaquely(false);
  observation_.Observe(widget_.get());
  Rebuild();
  widget_->Show();

  // bro-in: 150 ms, cubic-bezier(0.2, 0, 0, 1), from the corner.
  ui::Layer* layer = contents_->layer();
  const gfx::Point pivot(align_right_ ? contents_->ContentWidth() : 0,
                         above_ ? contents_->ContentHeight() : 0);
  gfx::Transform start;
  start.Translate(pivot.x(), pivot.y());
  start.Scale(0.96f, 0.96f);
  start.Translate(-pivot.x(), -pivot.y());
  layer->SetTransform(start);
  layer->SetOpacity(0);
  views::AnimationBuilder()
      .Once()
      .SetDuration(base::Milliseconds(150))
      .SetTransform(layer, gfx::Transform(), gfx::Tween::FAST_OUT_SLOW_IN_3)
      .SetOpacity(layer, 1, gfx::Tween::FAST_OUT_SLOW_IN_3);
}

void MenuHost::Close() {
  if (!widget_) {
    return;
  }
  observation_.Reset();
  contents_ = nullptr;
  stack_.clear();
  motion::FadeOut(std::move(widget_));
  closed_at_ = base::TimeTicks::Now();
  if (on_closed_) {
    std::move(on_closed_).Run();
  }
}

std::vector<views::View*> MenuHost::ContentsRows() {
  std::vector<views::View*> rows;
  if (contents_) {
    widget_->LayoutRootViewIfNecessary();
    for (views::View* row : contents_->children()) {
      rows.push_back(row);
    }
  }
  return rows;
}

void MenuHost::Push(BroMenu::PageFactory page) {
  stack_.push_back(std::move(page));
  Rebuild();
  // In from the right, and back from the left.
  motion::EnterTogether(ContentsRows(), gfx::Vector2d(16, 0));
}

void MenuHost::Pop() {
  if (stack_.size() > 1) {
    stack_.pop_back();
    Rebuild();
    motion::EnterTogether(ContentsRows(), gfx::Vector2d(-16, 0));
  }
}

void MenuHost::Rebuild() {
  if (!contents_ || stack_.empty()) {
    return;
  }
  // Built from a copy: picking a cell may change what the factory reads.
  BroMenu::PageFactory factory = stack_.back();
  contents_->SetPage(factory.Run(), stack_.size() > 1);
  Place();
  contents_->InvalidateLayout();
  contents_->SchedulePaint();
}

void MenuHost::Run(base::RepeatingClosure run) {
  // Not from inside the widget's own event: close and run just after.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::RepeatingClosure run) {
                       MenuHost::Get().Close();
                       if (run) {
                         run.Run();
                       }
                     },
                     std::move(run)));
}

void MenuHost::Place() {
  const gfx::Size size(contents_->ContentWidth(), contents_->ContentHeight());
  gfx::Rect bounds(align_right_ ? origin_.x() - size.width() : origin_.x(),
                   above_ ? origin_.y() - size.height() : origin_.y(),
                   size.width(), size.height());
  const gfx::Rect area =
      display::Screen::Get()->GetDisplayNearestPoint(origin_).work_area();
  bounds.AdjustToFit(area);
  widget_->SetBounds(bounds);
}

void MenuHost::OnWidgetActivationChanged(views::Widget* widget, bool active) {
  // Clicking elsewhere closes the menu.
  if (!active) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce([] { MenuHost::Get().Close(); }));
  }
}

void MenuHost::OnWidgetDestroying(views::Widget* widget) {
  observation_.Reset();
  contents_ = nullptr;
}

bool IsDark(const views::View* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(
             view->GetColorProvider()->GetColor(ui::kColorWindowBackground));
}

}  // namespace

// static
void BroMenu::ShowAt(views::View* parent,
                     const gfx::Point& screen_point,
                     PageFactory root,
                     SkColor accent) {
  if (!parent->GetWidget()) {
    return;
  }
  MenuHost::Get().Show(parent->GetWidget(), screen_point,
                       /*align_right=*/false, std::move(root), accent,
                       IsDark(parent), {});
}

// static
void BroMenu::ShowBelow(views::View* anchor,
                        PageFactory root,
                        SkColor accent,
                        base::OnceClosure on_closed) {
  if (!anchor->GetWidget()) {
    return;
  }
  const gfx::Rect bounds = anchor->GetBoundsInScreen();
  MenuHost::Get().Show(anchor->GetWidget(),
                       gfx::Point(bounds.right(), bounds.bottom() + 4),
                       /*align_right=*/true, std::move(root), accent,
                       IsDark(anchor), std::move(on_closed));
}

// static
void BroMenu::ShowAbove(views::View* anchor,
                        PageFactory root,
                        SkColor accent,
                        base::OnceClosure on_closed) {
  if (!anchor->GetWidget()) {
    return;
  }
  const gfx::Rect bounds = anchor->GetBoundsInScreen();
  MenuHost::Get().Show(anchor->GetWidget(),
                       gfx::Point(bounds.x(), bounds.y() - 4),
                       /*align_right=*/false, std::move(root), accent,
                       IsDark(anchor), std::move(on_closed), /*above=*/true);
}

// static
void BroMenu::Close() {
  MenuHost::Get().Close();
}

// static
bool BroMenu::IsShowing() {
  return MenuHost::Get().IsShowing();
}

// static
void BroMenu::OpenPage(PageFactory page) {
  MenuHost::Get().Push(std::move(page));
}

// static
bool BroMenu::ClosedJustNow() {
  return MenuHost::Get().ClosedJustNow();
}

// static
std::unique_ptr<views::View> BroMenu::MakeHueRing(const HueRing& ring,
                                                  SkColor accent,
                                                  bool dark) {
  return std::make_unique<HueRingView>(ring,
                                       Theme{.dark = dark, .accent = accent});
}

// static
std::vector<BroMenu::Screen> BroMenu::MakeScreens(
    const std::vector<gfx::Rect>& displays,
    size_t current,
    base::RepeatingCallback<void(size_t)> run) {
  // The widest display is drawn 66 px wide, the others to the same scale
  // (the mockup's 54×30, 56×35, 66×37).
  int widest = 1;
  for (const gfx::Rect& display : displays) {
    widest = std::max(widest, display.width());
  }
  std::vector<Screen> screens;
  for (size_t i = 0; i < displays.size(); ++i) {
    const float scale = 66.0f / widest;
    Screen screen;
    screen.number = static_cast<int>(i) + 1;
    screen.current = i == current;
    screen.size = gfx::Size(
        std::max(30, static_cast<int>(displays[i].width() * scale)),
        std::max(20, static_cast<int>(displays[i].height() * scale)));
    screen.run = base::BindRepeating(run, i);
    screens.push_back(std::move(screen));
  }
  return screens;
}

}  // namespace bro
