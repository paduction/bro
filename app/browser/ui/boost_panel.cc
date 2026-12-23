#include "bro/browser/ui/boost_panel.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/boosts/boost_css.h"
#include "bro/browser/boosts/boost_rules.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_menu.h"
#include "bro/browser/ui/bro_popover.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/page_bar.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/site_boost.h"
#include "bro/browser/ui/spaces_controller.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/ime/text_input_flags.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/render_text.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/textarea/textarea.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace bro {

namespace {

using boosts::Boost;

// As the site's menu: 296 px, 14 px inside, 12 px between the groups.
constexpr int kWidth = 296;
constexpr int kPadding = 14;
constexpr int kInnerWidth = kWidth - 2 * kPadding;
constexpr int kGroupGap = 12;
constexpr int kTileGap = 8;
constexpr int kTileRadius = 9;
constexpr int kRowHeight = 40;
constexpr int kCssHeight = 120;
// Over the neutral "no hue" (the ring's: 360 and up).
constexpr int kRingNoHue = 360;

// The panel's colors, as they were when it opened.
struct Colors {
  bool dark = false;
  SkColor accent = SK_ColorTRANSPARENT;
  SkColor text() const { return dark ? tokens::kTextDark : tokens::kTextLight; }
  SkColor secondary() const {
    return dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;
  }
  SkColor field() const {
    return dark ? tokens::kFieldDark : tokens::kFieldLight;
  }
  SkColor hover() const {
    return dark ? tokens::kHoverStrongDark : tokens::kHoverStrongLight;
  }
  SkColor hair() const { return dark ? tokens::kHairDark : tokens::kHairLight; }
};

gfx::FontList Small() {
  return gfx::FontList().DeriveWithSizeDelta(-1);
}

bool IsHot(const views::Button* button) {
  return button->GetState() == views::Button::STATE_HOVERED ||
         button->GetState() == views::Button::STATE_PRESSED;
}

void PaintFocus(gfx::Canvas* canvas,
                const views::View* view,
                float radius,
                SkColor accent) {
  if (!view->HasFocus()) {
    return;
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(2);
  flags.setColor(SkColorSetA(accent, 0x99));
  gfx::RectF ring(view->GetLocalBounds());
  ring.Inset(1);
  canvas->DrawRoundRect(ring, radius, flags);
}

views::Label* AddLabel(views::View* parent,
                       std::u16string text,
                       const gfx::FontList& font,
                       SkColor color) {
  auto* label =
      parent->AddChildView(std::make_unique<views::Label>(std::move(text)));
  label->SetFontList(font);
  label->SetEnabledColor(color);
  label->SetAutoColorReadabilityEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetBackgroundColor(SK_ColorTRANSPARENT);
  return label;
}

// The round icon before a switch (the site menu's).
class RoundIcon : public views::View {
  METADATA_HEADER(RoundIcon, views::View)

 public:
  RoundIcon(Icon icon, const Colors& colors, bool on)
      : icon_(icon), colors_(colors), on_(on) {
    SetPreferredSize(gfx::Size(30, 30));
  }
  void SetOn(bool on) {
    on_ = on;
    SchedulePaint();
  }
  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(on_ ? SkColorSetA(colors_.accent, 0x30) : colors_.field());
    canvas->DrawCircle(gfx::PointF(15, 15), 15, flags);
    PaintIcon(canvas, icon_, gfx::RectF(7.5f, 7.5f, 15, 15),
              on_ ? colors_.accent : colors_.secondary());
  }

 private:
  const Icon icon_;
  const Colors colors_;
  bool on_;
};

BEGIN_METADATA(RoundIcon)
END_METADATA

// One line: a name, a track and the value. A double click puts it back to its
// usual value.
class Slider : public views::View {
  METADATA_HEADER(Slider, views::View)

 public:
  struct Range {
    int min;
    int max;
    int step;
    int usual;
    // Where the track's color starts: what leaves the site as it is.
    int origin;
  };

  // `moved` runs at each move, `last` once the mouse lets go (or a key is
  // pressed).
  Slider(std::u16string name,
         Range range,
         int value,
         const Colors& colors,
         base::RepeatingCallback<void(int value, bool last)> moved)
      : name_(std::move(name)),
        range_(range),
        value_(value),
        colors_(colors),
        moved_(std::move(moved)) {
    SetPreferredSize(gfx::Size(kInnerWidth, kHeight));
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetRole(ax::mojom::Role::kSlider);
    GetViewAccessibility().SetName(name_);
    GetViewAccessibility().SetValue(ValueText());
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const float alpha = GetEnabled() ? 1 : 0.4f;
    auto faded = [&](SkColor color) {
      return SkColorSetA(color, SkColorGetA(color) * alpha);
    };
    canvas->DrawStringRectWithFlags(
        name_, Small(), faded(colors_.text()),
        gfx::Rect(0, 0, kTrackLeft - 8, height()),
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    canvas->DrawStringRectWithFlags(
        ValueText(), Small(), faded(colors_.secondary()),
        gfx::Rect(width() - kValueWidth, 0, kValueWidth, height()),
        gfx::Canvas::TEXT_ALIGN_RIGHT | gfx::Canvas::NO_SUBPIXEL_RENDERING);

    const float y = height() / 2.f;
    const float start = XOf(range_.min);
    const float end = XOf(range_.max);
    const float knob = XOf(value_);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(faded(colors_.hover()));
    canvas->DrawRoundRect(gfx::RectF(start, y - 2, end - start, 4), 2, flags);
    const float origin = XOf(range_.origin);
    flags.setColor(faded(colors_.accent));
    canvas->DrawRoundRect(gfx::RectF(std::min(origin, knob), y - 2,
                                     std::abs(knob - origin), 4),
                          2, flags);
    if (range_.origin != range_.min) {
      flags.setColor(faded(colors_.secondary()));
      canvas->DrawCircle(gfx::PointF(origin, y), 2, flags);
    }
    if (HasFocus()) {
      flags.setColor(SkColorSetA(colors_.accent, 0x40));
      canvas->DrawCircle(gfx::PointF(knob, y), 11, flags);
    }
    flags.setColor(GetEnabled() ? SK_ColorWHITE
                                : color_utils::AlphaBlend(
                                      SK_ColorWHITE, SK_ColorGRAY, alpha));
    flags.setLooper(gfx::CreateShadowDrawLooper(
        {gfx::ShadowValue(gfx::Vector2d(0, 1), 2,
                          SkColorSetA(SK_ColorBLACK, 0x38)),
         gfx::ShadowValue(gfx::Vector2d(), 1,
                          SkColorSetA(SK_ColorBLACK, 0x24))}));
    canvas->DrawCircle(gfx::PointF(knob, y), 7, flags);
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (!event.IsOnlyLeftMouseButton() || !GetEnabled()) {
      return false;
    }
    if (event.GetClickCount() == 2) {
      Set(range_.usual, /*last=*/true);
      return false;  // Not dragged from there.
    }
    Follow(event.x());
    return true;
  }
  bool OnMouseDragged(const ui::MouseEvent& event) override {
    Follow(event.x());
    return true;
  }
  void OnMouseReleased(const ui::MouseEvent& event) override {
    moved_.Run(value_, /*last=*/true);
  }
  void OnMouseCaptureLost() override { moved_.Run(value_, /*last=*/true); }

  bool OnKeyPressed(const ui::KeyEvent& event) override {
    if (!GetEnabled()) {
      return false;
    }
    switch (event.key_code()) {
      case ui::VKEY_LEFT:
      case ui::VKEY_DOWN:
        Set(value_ - range_.step, /*last=*/true);
        return true;
      case ui::VKEY_RIGHT:
      case ui::VKEY_UP:
        Set(value_ + range_.step, /*last=*/true);
        return true;
      default:
        return false;
    }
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
  static constexpr int kHeight = 26;
  static constexpr int kTrackLeft = 98;
  static constexpr int kValueWidth = 42;
  static constexpr int kKnob = 7;

  std::u16string ValueText() const {
    return base::StrCat({base::NumberToString16(value_), u" %"});
  }
  float XOf(int value) const {
    const float left = kTrackLeft + kKnob;
    const float right = width() - kValueWidth - 6 - kKnob;
    return left + (right - left) * (value - range_.min) /
                      static_cast<float>(range_.max - range_.min);
  }
  void Follow(int x) {
    const float left = XOf(range_.min);
    const float part = (x - left) / (XOf(range_.max) - left);
    const int steps = static_cast<int>(std::lround(
        std::clamp(part, 0.f, 1.f) * (range_.max - range_.min) / range_.step));
    Set(range_.min + steps * range_.step, /*last=*/false);
  }
  void Set(int value, bool last) {
    value = std::clamp(value, range_.min, range_.max);
    if (value == value_) {
      return;
    }
    value_ = value;
    GetViewAccessibility().SetValue(ValueText());
    SchedulePaint();
    moved_.Run(value_, last);
  }

  const std::u16string name_;
  const Range range_;
  int value_;
  const Colors colors_;
  const base::RepeatingCallback<void(int, bool)> moved_;
};

BEGIN_METADATA(Slider)
END_METADATA

// "Aa" in a font, over its short name.
class FontTile : public views::Button {
  METADATA_HEADER(FontTile, views::Button)

 public:
  FontTile(PressedCallback callback,
           boosts::Font font,
           std::u16string caption,
           std::u16string name,
           bool chosen,
           const Colors& colors)
      : views::Button(std::move(callback)),
        font_(font),
        caption_(std::move(caption)),
        chosen_(chosen),
        colors_(colors) {
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
    SetInstallFocusRingOnFocus(false);
  }

  boosts::Font font() const { return font_; }
  void SetChosen(bool chosen) {
    chosen_ = chosen;
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(chosen_      ? SkColorSetA(colors_.accent, 0x30)
                   : IsHot(this) ? colors_.hover()
                                 : colors_.field());
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kTileRadius, flags);
    const int align =
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING;
    canvas->DrawStringRectWithFlags(
        u"Aa", Sample(), chosen_ ? colors_.accent : colors_.text(),
        gfx::Rect(0, 8, width(), 24), align);
    canvas->DrawStringRectWithFlags(
        caption_, gfx::FontList().DeriveWithSizeDelta(-2),
        chosen_ ? colors_.accent : colors_.secondary(),
        gfx::Rect(2, 33, width() - 4, 16), align);
    PaintFocus(canvas, this, kTileRadius, colors_.accent);
  }

 private:
  gfx::FontList Sample() const {
    constexpr int kSize = 18;
    const char* family = nullptr;
    switch (font_) {
      case boosts::Font::kSite:
      case boosts::Font::kSystem:
        break;
      case boosts::Font::kSerif:
        family = "Charter";
        break;
      case boosts::Font::kMono:
        family = "Menlo";
        break;
      case boosts::Font::kRounded:
        family = "Hiragino Maru Gothic ProN";
        break;
    }
    return family ? gfx::FontList({family}, gfx::Font::NORMAL, kSize,
                                  gfx::Font::Weight::NORMAL)
                  : gfx::FontList().DeriveWithSizeDelta(kSize - 13);
  }

  const boosts::Font font_;
  const std::u16string caption_;
  bool chosen_;
  const Colors colors_;
};

BEGIN_METADATA(FontTile)
END_METADATA

// Equal columns.
class Columns : public views::View {
  METADATA_HEADER(Columns, views::View)

 public:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(kInnerWidth, 54);
  }
  void Layout(PassKey) override {
    const int count = static_cast<int>(children().size());
    const float column =
        (width() - (count - 1) * kTileGap) / static_cast<float>(count);
    for (int i = 0; i < count; ++i) {
      children()[i]->SetBounds(static_cast<int>(i * (column + kTileGap)), 0,
                               static_cast<int>(column), height());
    }
  }
};

BEGIN_METADATA(Columns)
END_METADATA

// A row as wide as the panel: an icon, a text and, at the right, an arrow (or
// a chevron turned down while what it unfolds shows).
class RowButton : public views::Button {
  METADATA_HEADER(RowButton, views::Button)

 public:
  enum class End { kOpens, kFolded, kUnfolded, kNothing };

  RowButton(PressedCallback callback,
            Icon icon,
            std::u16string text,
            End end,
            const Colors& colors)
      : views::Button(std::move(callback)),
        icon_(icon),
        text_(std::move(text)),
        end_(end),
        colors_(colors) {
    GetViewAccessibility().SetName(text_);
    SetInstallFocusRingOnFocus(false);
    SetPreferredSize(gfx::Size(kInnerWidth, kRowHeight));
    if (end == End::kFolded) {
      GetViewAccessibility().SetIsCollapsed();
    } else if (end == End::kUnfolded) {
      GetViewAccessibility().SetIsExpanded();
    }
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(IsHot(this) ? colors_.hover() : colors_.field());
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kTileRadius, flags);
    const float y = (height() - 15) / 2.f;
    PaintIcon(canvas, icon_, gfx::RectF(12, y, 15, 15), colors_.secondary());
    canvas->DrawStringRectWithFlags(
        text_, gfx::FontList(), colors_.text(),
        gfx::Rect(36, 0, width() - 36 - 32, height()),
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    if (end_ != End::kNothing) {
      const gfx::PointF center(width() - 18.5f, height() / 2.f);
      canvas->Save();
      canvas->Translate(gfx::Vector2d(std::lround(center.x()),
                                      std::lround(center.y())));
      if (end_ == End::kUnfolded) {
        canvas->sk_canvas()->rotate(90);
      }
      PaintIcon(canvas, Icon::kChevron, gfx::RectF(-6.5f, -6.5f, 13, 13),
                colors_.secondary());
      canvas->Restore();
    }
    PaintFocus(canvas, this, kTileRadius, colors_.accent);
  }

 private:
  const Icon icon_;
  const std::u16string text_;
  const End end_;
  const Colors colors_;
};

BEGIN_METADATA(RowButton)
END_METADATA

// The cross that takes a hidden element off the list.
class RemoveButton : public views::Button {
  METADATA_HEADER(RemoveButton, views::Button)

 public:
  RemoveButton(PressedCallback callback,
               const std::u16string& name,
               const Colors& colors)
      : views::Button(std::move(callback)), colors_(colors) {
    SetPreferredSize(gfx::Size(22, 22));
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
    SetInstallFocusRingOnFocus(false);
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (IsHot(this)) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(colors_.hover());
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 6, flags);
    }
    PaintIcon(canvas, Icon::kX, gfx::RectF(6, 6, 10, 10),
              IsHot(this) ? colors_.text() : colors_.secondary());
    PaintFocus(canvas, this, 6, colors_.accent);
  }

 private:
  const Colors colors_;
};

BEGIN_METADATA(RemoveButton)
END_METADATA

// A small text button ("Couleurs du site").
class Link : public views::Button {
  METADATA_HEADER(Link, views::Button)

 public:
  Link(PressedCallback callback, std::u16string text, const Colors& colors)
      : views::Button(std::move(callback)),
        text_(std::move(text)),
        colors_(colors) {
    GetViewAccessibility().SetName(text_);
    SetInstallFocusRingOnFocus(false);
    SetPreferredSize(
        gfx::Size(gfx::GetStringWidth(text_, Small()) + 20, 22));
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(IsHot(this) ? colors_.hover() : colors_.field());
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), height() / 2.f, flags);
    canvas->DrawStringRectWithFlags(
        text_, Small(), IsHot(this) ? colors_.text() : colors_.secondary(),
        GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    PaintFocus(canvas, this, height() / 2.f, colors_.accent);
  }

 private:
  const std::u16string text_;
  const Colors colors_;
};

BEGIN_METADATA(Link)
END_METADATA

// The CSS: a text that scrolls in itself only when it is taller than its
// field, else the panel does (as "Mes filtres", adblock_settings.cc).
class CssArea : public views::Textarea {
  METADATA_HEADER(CssArea, views::Textarea)

 public:
  bool OnMouseWheel(const ui::MouseWheelEvent& event) override {
    return Overflows() && views::Textarea::OnMouseWheel(event);
  }
  void OnScrollEvent(ui::ScrollEvent* event) override {
    if (event->type() == ui::EventType::kScroll &&
        OnMouseWheel(ui::MouseWheelEvent(*event))) {
      event->SetHandled();
    }
  }

 private:
  bool Overflows() {
    return GetRenderText()->GetStringSize().height() >
           GetRenderText()->display_rect().height();
  }
};

BEGIN_METADATA(CssArea)
END_METADATA

class CssField : public views::View {
  METADATA_HEADER(CssField, views::View)

 public:
  CssField(const std::u16string& css,
           views::TextfieldController* controller,
           const Colors& colors)
      : colors_(colors) {
    SetLayoutManager(std::make_unique<views::FillLayout>());
    SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 8)));
    SetPreferredSize(gfx::Size(kInnerWidth, kCssHeight));
    area_ = AddChildView(std::make_unique<CssArea>());
    area_->SetBorder(nullptr);
    area_->SetBackgroundEnabled(false);
    area_->SetFontList(gfx::FontList({"Menlo"}, gfx::Font::NORMAL, 11,
                                     gfx::Font::Weight::NORMAL));
    area_->SetTextInputFlags(ui::TEXT_INPUT_FLAG_AUTOCORRECT_OFF |
                             ui::TEXT_INPUT_FLAG_SPELLCHECK_OFF);
    area_->SetPlaceholderText(u"h1 {\n  letter-spacing: 0;\n}");
    area_->GetViewAccessibility().SetName(Tr(u"Votre CSS"));
    area_->SetText(css);
    area_->set_controller(controller);
  }
  ~CssField() override { area_->set_controller(nullptr); }

  views::Textarea* area() { return area_; }

  void OnPaint(gfx::Canvas* canvas) override {
    gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(colors_.field());
    canvas->DrawRoundRect(bounds, kTileRadius, flags);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(colors_.hair());
    bounds.Inset(0.5f);
    canvas->DrawRoundRect(bounds, kTileRadius, flags);
  }

 private:
  const Colors colors_;
  raw_ptr<views::Textarea> area_ = nullptr;
};

BEGIN_METADATA(CssField)
END_METADATA

class PanelContents : public views::BoxLayoutView {
  METADATA_HEADER(PanelContents, views::BoxLayoutView)

 public:
  PanelContents() {
    SetOrientation(views::BoxLayout::Orientation::kVertical);
    SetBetweenChildSpacing(kGroupGap);
    SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
    AddAccelerator(ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE));
  }
  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    BoostPanel::Close();
    return true;
  }
};

BEGIN_METADATA(PanelContents)
END_METADATA

class Panel;
std::unique_ptr<Panel>& Instance() {
  static base::NoDestructor<std::unique_ptr<Panel>> instance;
  return *instance;
}

content::WebContents* ActiveContents(SpacesController* controller) {
  tabs::TabInterface* tab = controller->ActiveTab();
  return tab ? tab->GetContents() : nullptr;
}

class Panel : public views::WidgetObserver,
              public views::TextfieldController,
              public content::WebContentsObserver {
 public:
  Panel(BrowserView* browser_view,
        SpacesController* controller,
        content::WebContents* contents,
        std::string site)
      : content::WebContentsObserver(contents),
        browser_view_(browser_view),
        controller_(controller->GetWeakPtr()),
        profile_(profiles::BroProfileOf(contents)
                     ->GetWeakPtr()),
        site_(std::move(site)),
        boost_(SiteBoost::Of(profile_.get(), site_)),
        css_shown_(!boost_.css.empty()) {
    colors_ = {.dark = IsDarkTheme(browser_view),
               .accent = spaces::AccentColor(controller->active_space().hue)};

    // Under the site's button in the page's bar; without it, at the page's
    // top right corner.
    PageBar* bar = PageBar::ActiveIn(browser_view);
    if (bar && bar->site_button()) {
      const gfx::Rect button = bar->site_button()->GetBoundsInScreen();
      corner_ = gfx::Point(button.right(), button.bottom() + 5);
    } else {
      const gfx::Rect page = contents->GetContainerBounds();
      corner_ = gfx::Point(page.right() - 12, page.y() + 12);
    }

    auto scroll = std::make_unique<views::ScrollView>();
    scroll->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    scroll->SetVerticalScrollBarMode(
        views::ScrollView::ScrollBarMode::kHiddenButEnabled);
    scroll->SetDrawOverflowIndicator(false);
    scroll->SetBackgroundColor(std::nullopt);
    content_ = scroll->SetContents(std::make_unique<PanelContents>());
    // What the screen holds under the bar.
    const gfx::Rect screen = display::Screen::Get()
                                 ->GetDisplayNearestPoint(corner_)
                                 .work_area();
    scroll->ClipHeightTo(
        0, std::max(240, screen.bottom() - corner_.y() - 2 * kPadding - 8));
    Fill();

    auto frame = std::make_unique<PopoverFrame>(
        std::move(scroll), tokens::kRadiusPopover, gfx::Insets(kPadding));
    frame_ = frame.get();
    widget_ = ShowPopover(browser_view->GetWidget(), std::move(frame),
                          CardBounds(), /*activatable=*/true, "BroBoostPanel");
    widget_->AddObserver(this);
  }

  ~Panel() override {
    SaveIfNeeded();
    Forget();
    if (widget_) {
      widget_->RemoveObserver(this);
      motion::FadeOut(std::move(widget_));
    }
  }

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override {
    if (!active) {
      CloseLater();
    }
  }
  void OnWidgetDestroying(views::Widget* widget) override {
    widget->RemoveObserver(this);
    Forget();
    // Its owner is its native window, gone with the browser's.
    CloseLater();
  }

  // views::TextfieldController (the CSS):
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override {
    boost_.css = base::UTF16ToUTF8(new_contents);
    css_warning_->SetVisible(boosts::HasBlockedCss(boost_.css));
    Change(/*last=*/false);
    Resize();
  }

  // content::WebContentsObserver:
  void PrimaryPageChanged(content::Page& page) override { CloseLater(); }
  void OnVisibilityChanged(content::Visibility visibility) override {
    if (visibility == content::Visibility::HIDDEN) {
      CloseLater();
    }
  }
  void WebContentsDestroyed() override { CloseLater(); }

 private:
  // The panel may be asked to close from its own views' or window's events.
  void CloseLater() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<Panel> self) {
                         if (self) {
                           BoostPanel::Close();
                         }
                       },
                       weak_factory_.GetWeakPtr()));
  }

  // The views are gone, or about to be.
  void Forget() {
    ForgetRows();
    content_ = nullptr;
    frame_ = nullptr;
  }
  void ForgetRows() {
    if (css_area_) {
      css_area_->set_controller(nullptr);
    }
    css_area_ = nullptr;
    css_warning_ = nullptr;
    toggle_ = nullptr;
    toggle_icon_ = nullptr;
    dark_icon_ = nullptr;
    tint_ = nullptr;
    full_ = nullptr;
  }

  gfx::Rect CardBounds() const {
    const gfx::Size size = frame_->CardSize(kWidth);
    return gfx::Rect(corner_.x() - size.width(), corner_.y(), size.width(),
                     size.height());
  }
  void Resize() {
    if (widget_ && frame_) {
      widget_->SetBounds(PopoverWindowBounds(CardBounds()));
    }
  }

  // Made again after what adds or removes rows: not from their own event.
  void RefillLater() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<Panel> self) {
                         if (self && self->content_) {
                           self->Fill();
                           self->Resize();
                         }
                       },
                       weak_factory_.GetWeakPtr()));
  }

  // The page shows `boost_`; `last`: it is kept too (a slider let go).
  // Anything changed turns the Boost on.
  void Change(bool last) {
    if (!boost_.enabled) {
      boost_.enabled = true;
      if (toggle_) {
        toggle_->SetIsOn(true);
        toggle_icon_->SetOn(true);
      }
    }
    Show(last);
    // "Tout remettre" comes with the first change; a change also takes away
    // what "Rétablir mon Boost" would have brought back.
    if (last &&
        (reset_.has_value() || footer_shown_ == boost_.IsEmpty())) {
      reset_.reset();
      RefillLater();
    }
  }
  void Show(bool last) {
    unsaved_ = true;
    if (last) {
      SaveIfNeeded();
    } else if (SiteBoost* tab = web_contents()
                                    ? SiteBoost::FromWebContents(web_contents())
                                    : nullptr) {
      tab->Preview(boost_);
    }
  }
  void SaveIfNeeded() {
    if (!unsaved_ || !profile_) {
      return;
    }
    unsaved_ = false;
    if (!SiteBoost::Save(profile_.get(), site_, boost_) && full_) {
      full_->SetVisible(true);
      Resize();
    }
  }

  views::BoxLayoutView* Group(int gap) {
    auto* group =
        content_->AddChildView(std::make_unique<views::BoxLayoutView>());
    group->SetOrientation(views::BoxLayout::Orientation::kVertical);
    group->SetBetweenChildSpacing(gap);
    group->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    return group;
  }

  void Fill() {
    ForgetRows();
    content_->RemoveAllChildViews();

    toggle_ = AddSwitch(
        content_, Icon::kBrush, Tr(u"Boost"), base::UTF8ToUTF16(site_),
        boost_.enabled, &toggle_icon_,
        base::BindRepeating(
            [](Panel* self, bool on) {
              self->boost_.enabled = on;
              self->Show(/*last=*/true);
            },
            base::Unretained(this)));
    full_ = AddNote(content_,
                    Tr(u"Vous avez déjà beaucoup de Boosts. Supprimez-en un "
                       u"dans les Réglages pour garder celui-ci."));
    full_->SetVisible(false);
    AddColors();
    AddText();
    AddHidden();
    AddCss();
    AddFooter();
    content_->InvalidateLayout();
  }

  void AddColors() {
    auto* group = Group(4);
    auto* title = group->AddChildView(std::make_unique<views::BoxLayoutView>());
    title->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    title->SetMinimumCrossAxisSize(22);
    title->SetFlexForView(
        AddLabel(title, Tr(u"Couleur"), SemiBold(), colors_.text()), 1);
    if (boost_.hue != boosts::kNoHue) {
      title->AddChildView(std::make_unique<Link>(
          base::BindRepeating(
              [](Panel* self) {
                self->boost_.hue = boosts::kNoHue;
                self->Change(/*last=*/true);
                self->RefillLater();
              },
              base::Unretained(this)),
          Tr(u"Couleurs du site"), colors_));
    }

    BroMenu::HueRing ring;
    ring.hue = boost_.hue == boosts::kNoHue ? kRingNoHue : boost_.hue;
    ring.ticks.assign(std::begin(spaces::kSpaceHues),
                      std::end(spaces::kSpaceHues));
    ring.rotation = -spaces::NearestSpaceHue(0);
    // Without a hue, the center shows the site's: none.
    ring.color = base::BindRepeating(
        [](SkColor none, int hue) {
          return hue >= kRingNoHue ? none : spaces::AccentColor(hue);
        },
        colors_.secondary());
    ring.center = base::BindRepeating(
        [](SkColor field, int hue) {
          return hue >= kRingNoHue
                     ? field
                     : SkColorSetA(spaces::AccentColor(hue), 0x38);
        },
        colors_.field());
    ring.preview = base::BindRepeating(
        [](base::WeakPtr<Panel> self, int hue) {
          if (self) {
            self->PickHue(hue, /*last=*/false);
          }
        },
        weak_factory_.GetWeakPtr());
    ring.pick = base::BindRepeating(
        [](base::WeakPtr<Panel> self, int hue) {
          if (self) {
            self->PickHue(hue, /*last=*/true);
          }
        },
        weak_factory_.GetWeakPtr());
    group->AddChildView(
        BroMenu::MakeHueRing(ring, colors_.accent, colors_.dark));

    tint_ = AddSlider(group, Tr(u"Intensité"), {5, 100, 5, 40, 5}, &Boost::tint);
    tint_->SetEnabled(boost_.hue != boosts::kNoHue);
    AddSlider(group, Tr(u"Luminosité"),
              {boosts::kMinBrightness, boosts::kMaxBrightness, 5, 100, 100},
              &Boost::brightness);
    AddSlider(group, Tr(u"Contraste"),
              {boosts::kMinContrast, boosts::kMaxContrast, 5, 100, 100},
              &Boost::contrast);

    AddSwitch(group, Icon::kMoon, Tr(u"Mode sombre"),
              Tr(u"Même si le site n’en a pas"), boost_.dark, &dark_icon_,
              base::BindRepeating(
                  [](Panel* self, bool on) {
                    self->boost_.dark = on;
                    self->Change(/*last=*/true);
                  },
                  base::Unretained(this)));
  }

  void PickHue(int hue, bool last) {
    const bool had_none = boost_.hue == boosts::kNoHue;
    boost_.hue = std::clamp(hue, 0, 359);
    if (tint_) {
      tint_->SetEnabled(true);
    }
    Change(last);
    // "Couleurs du site" appears; not while the ring is dragged.
    ring_had_none_ |= had_none;
    if (last && std::exchange(ring_had_none_, false)) {
      RefillLater();
    }
  }

  void AddText() {
    auto* group = Group(8);
    AddLabel(group, Tr(u"Texte"), SemiBold(), colors_.text());
    auto* fonts = group->AddChildView(std::make_unique<Columns>());
    auto add = [&](boosts::Font font, std::u16string caption,
                   std::u16string name) {
      fonts->AddChildView(std::make_unique<FontTile>(
          base::BindRepeating(
              [](Panel* self, views::View* fonts, boosts::Font font) {
                self->boost_.font = font;
                self->Change(/*last=*/true);
                for (views::View* view : fonts->children()) {
                  auto* tile = views::AsViewClass<FontTile>(view);
                  tile->SetChosen(tile->font() == font);
                }
              },
              base::Unretained(this), base::Unretained(fonts), font),
          font, std::move(caption), std::move(name), boost_.font == font,
          colors_));
    };
    add(boosts::Font::kSite, Tr(u"Du site"), Tr(u"La police du site"));
    add(boosts::Font::kSystem, Tr(u"Mac"),
        Tr(u"San Francisco, la police de macOS"));
    add(boosts::Font::kSerif, TrIn(u"police", u"Livre"),
        Tr(u"New York si elle est installée, sinon Charter"));
    add(boosts::Font::kMono, Tr(u"Fixe"),
        Tr(u"Lettres toutes de la même largeur"));
    add(boosts::Font::kRounded, Tr(u"Ronde"), Tr(u"Lettres arrondies"));
    AddSlider(group, Tr(u"Taille"),
              {boosts::kMinTextSize, boosts::kMaxTextSize, 5, 100, 100},
              &Boost::text_size);
  }

  void AddHidden() {
    auto* group = Group(4);
    group->AddChildView(std::make_unique<RowButton>(
        base::BindRepeating(
            [](Panel* self) {
              if (self->controller_) {
                // Closes the panel.
                base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                    FROM_HERE,
                    base::BindOnce(
                        [](base::WeakPtr<SpacesController> controller,
                           BrowserView* browser_view) {
                          if (controller) {
                            BoostPanel::HideElements(browser_view,
                                                     controller.get());
                          }
                        },
                        self->controller_, self->browser_view_.get()));
              }
            },
            base::Unretained(this)),
        Icon::kEye, Tr(u"Masquer des éléments"), RowButton::End::kOpens,
        colors_));
    for (size_t i = 0; i < boost_.hidden.size(); ++i) {
      const boosts::HiddenElement& element = boost_.hidden[i];
      auto* row = group->AddChildView(std::make_unique<views::BoxLayoutView>());
      row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
      row->SetInsideBorderInsets(gfx::Insets::TLBR(0, 12, 0, 8));
      row->SetMinimumCrossAxisSize(26);
      const std::u16string name = base::UTF8ToUTF16(
          element.label.empty() ? element.selector : element.label);
      views::Label* label = AddLabel(row, name, Small(), colors_.secondary());
      label->SetElideBehavior(gfx::ELIDE_TAIL);
      label->SetCustomTooltipText(base::UTF8ToUTF16(element.selector));
      row->SetFlexForView(label, 1);
      row->AddChildView(std::make_unique<RemoveButton>(
          base::BindRepeating(
              [](Panel* self, const std::string& selector) {
                std::erase_if(self->boost_.hidden,
                              [&](const boosts::HiddenElement& hidden) {
                                return hidden.selector == selector;
                              });
                self->Change(/*last=*/true);
                self->RefillLater();
              },
              base::Unretained(this), element.selector),
          Tr(u"Afficher de nouveau"), colors_));
    }
  }

  void AddCss() {
    auto* group = Group(6);
    group->AddChildView(std::make_unique<RowButton>(
        base::BindRepeating(
            [](Panel* self) {
              self->css_shown_ = !self->css_shown_;
              self->SaveIfNeeded();
              self->RefillLater();
            },
            base::Unretained(this)),
        Icon::kCode, Tr(u"CSS, pour les curieux"),
        css_shown_ ? RowButton::End::kUnfolded : RowButton::End::kFolded,
        colors_));
    if (!css_shown_) {
      return;
    }
    css_area_ = group
                    ->AddChildView(std::make_unique<CssField>(
                        base::UTF8ToUTF16(boost_.css), this, colors_))
                    ->area();
    css_warning_ = AddNote(
        group, Tr(u"Bro ne charge rien depuis ce CSS : url(), @import et "
                  u"@font-face sont ignorés."));
    css_warning_->SetVisible(boosts::HasBlockedCss(boost_.css));
  }

  void AddFooter() {
    const bool undo = reset_.has_value();
    footer_shown_ = undo || !boost_.IsEmpty();
    if (!footer_shown_) {
      return;
    }
    auto* group = Group(0);
    group->AddChildView(std::make_unique<RowButton>(
        base::BindRepeating(
            [](Panel* self) {
              if (self->reset_) {
                self->boost_ = *std::exchange(self->reset_, std::nullopt);
              } else {
                self->reset_ = std::exchange(self->boost_, Boost());
              }
              self->css_shown_ = !self->boost_.css.empty();
              self->Show(/*last=*/true);
              self->RefillLater();
            },
            base::Unretained(this)),
        undo ? Icon::kBack : Icon::kReload,
        undo ? Tr(u"Rétablir mon Boost") : Tr(u"Tout remettre"),
        RowButton::End::kNothing, colors_));
  }

  Slider* AddSlider(views::View* group,
                    std::u16string name,
                    Slider::Range range,
                    int Boost::* field) {
    return group->AddChildView(std::make_unique<Slider>(
        std::move(name), range, boost_.*field, colors_,
        base::BindRepeating(
            [](Panel* self, int Boost::* field, int value, bool last) {
              if (self->boost_.*field == value && !self->unsaved_) {
                return;
              }
              self->boost_.*field = value;
              self->Change(last);
            },
            base::Unretained(this), field)));
  }

  views::ToggleButton* AddSwitch(
      views::View* parent,
      Icon icon,
      std::u16string title,
      std::u16string text,
      bool on,
      raw_ptr<RoundIcon>* round,
      base::RepeatingCallback<void(bool)> change) {
    auto* row = parent->AddChildView(std::make_unique<views::BoxLayoutView>());
    row->SetBetweenChildSpacing(10);
    row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    *round = row->AddChildView(std::make_unique<RoundIcon>(icon, colors_, on));
    auto* texts = row->AddChildView(std::make_unique<views::BoxLayoutView>());
    texts->SetOrientation(views::BoxLayout::Orientation::kVertical);
    row->SetFlexForView(texts, 1);
    AddLabel(texts, title,
             gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM),
             colors_.text());
    AddLabel(texts, std::move(text), Small(), colors_.secondary())
        ->SetElideBehavior(gfx::ELIDE_TAIL);
    auto* toggle = row->AddChildView(std::make_unique<views::ToggleButton>());
    toggle->SetIsOn(on);
    toggle->SetThumbOnColor(SK_ColorWHITE);
    toggle->SetTrackOnColor(colors_.accent);
    toggle->GetViewAccessibility().SetName(title);
    toggle->SetCallback(base::BindRepeating(
        [](views::ToggleButton* toggle, RoundIcon* icon,
           const base::RepeatingCallback<void(bool)>& change) {
          icon->SetOn(toggle->GetIsOn());
          change.Run(toggle->GetIsOn());
        },
        base::Unretained(toggle), base::Unretained(round->get()),
        std::move(change)));
    return toggle;
  }

  views::Label* AddNote(views::View* parent, std::u16string text) {
    views::Label* label =
        AddLabel(parent, std::move(text), Small(), colors_.secondary());
    label->SetMultiLine(true);
    label->SetMaximumWidth(kInnerWidth);
    return label;
  }

  static gfx::FontList SemiBold() {
    return gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD);
  }

  const raw_ptr<BrowserView> browser_view_;
  const base::WeakPtr<SpacesController> controller_;
  const base::WeakPtr<Profile> profile_;
  const std::string site_;
  Boost boost_;
  // Shown in the page, not kept yet.
  bool unsaved_ = false;
  // The Boost "Tout remettre" took away, until the panel closes.
  std::optional<Boost> reset_;
  bool footer_shown_ = false;
  bool css_shown_;
  bool ring_had_none_ = false;
  Colors colors_;
  // The card's top right corner, on screen.
  gfx::Point corner_;

  raw_ptr<PopoverFrame> frame_ = nullptr;
  raw_ptr<PanelContents> content_ = nullptr;
  raw_ptr<views::ToggleButton> toggle_ = nullptr;
  raw_ptr<RoundIcon> toggle_icon_ = nullptr;
  raw_ptr<RoundIcon> dark_icon_ = nullptr;
  raw_ptr<Slider> tint_ = nullptr;
  raw_ptr<views::Textarea> css_area_ = nullptr;
  raw_ptr<views::Label> css_warning_ = nullptr;
  raw_ptr<views::Label> full_ = nullptr;
  std::unique_ptr<views::Widget> widget_;
  base::WeakPtrFactory<Panel> weak_factory_{this};
};

}  // namespace

// static
void BoostPanel::Show(BrowserView* browser_view, SpacesController* controller) {
  Close();
  content::WebContents* contents = ActiveContents(controller);
  std::string site = SiteBoost::EditableSite(contents);
  if (!site.empty()) {
    Instance() = std::make_unique<Panel>(browser_view, controller, contents,
                                         std::move(site));
  }
}

// static
void BoostPanel::Close() {
  // Out of its place first: what it saves may come back here.
  std::unique_ptr<Panel> panel = std::move(Instance());
}

// static
void BoostPanel::HideElements(BrowserView* browser_view,
                              SpacesController* controller) {
  Close();
  content::WebContents* contents = ActiveContents(controller);
  SiteBoost* tab = contents ? SiteBoost::FromWebContents(contents) : nullptr;
  if (!tab) {
    return;
  }
  tab->StartZap(base::BindOnce(
      [](base::WeakPtr<SpacesController> controller,
         base::WeakPtr<content::WebContents> contents,
         BrowserView* browser_view) {
        // The controller goes before its window.
        if (controller && contents &&
            ActiveContents(controller.get()) == contents.get()) {
          Show(browser_view, controller.get());
        }
      },
      controller->GetWeakPtr(), contents->GetWeakPtr(), browser_view));
}

std::u16string BoostSummary(const Boost& boost) {
  std::vector<std::u16string> parts;
  if (boost.has_tint()) {
    parts.push_back(Tr(u"couleur"));
  }
  if (boost.brightness != 100) {
    parts.push_back(Tr(u"luminosité"));
  }
  if (boost.contrast != 100) {
    parts.push_back(Tr(u"contraste"));
  }
  if (boost.dark) {
    parts.push_back(Tr(u"mode sombre"));
  }
  if (boost.font != boosts::Font::kSite) {
    parts.push_back(Tr(u"police"));
  }
  if (boost.text_size != 100) {
    parts.push_back(Tr(u"taille du texte"));
  }
  if (boost.hidden.size() == 1) {
    parts.push_back(Tr(u"1 élément masqué"));
  } else if (!boost.hidden.empty()) {
    parts.push_back(Tr(u"$1 éléments masqués",
                       {base::NumberToString16(boost.hidden.size())}));
  }
  if (!boost.css.empty()) {
    parts.push_back(u"CSS");
  }
  std::u16string text;
  for (const std::u16string& part : parts) {
    base::StrAppend(&text, {text.empty() ? u"" : u", ", part});
  }
  // A sentence of its own.
  if (!text.empty() && text[0] >= u'a' && text[0] <= u'z') {
    text[0] += u'A' - u'a';
  }
  return text;
}

}  // namespace bro
