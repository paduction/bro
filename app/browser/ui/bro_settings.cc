#include "bro/browser/ui/bro_settings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/i18n/time_formatting.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "bro/browser/adblock/list_manager.h"
#include "bro/browser/ai/page_watch.h"
#include "bro/browser/boosts/boost_rules.h"
#include "bro/browser/focus/focus_session.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "bro/browser/spaces/archive.h"
#include "bro/browser/spaces/link_rules.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/sync/bro_sync_service.h"
#include "bro/browser/sync/icloud_passwords.h"
#include "bro/browser/ui/adblock_settings.h"
#include "bro/browser/ui/app_icon.h"
#include "bro/browser/ui/appearance.h"
#include "bro/browser/ui/apple_ai.h"
#include "bro/browser/ui/boost_panel.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_menu.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/import_panel.h"
#include "bro/browser/ui/invites.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/page_watcher.h"
#include "bro/browser/ui/shortcuts_settings.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/site_boost.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/browser/ui/update_checker.h"
#include "bro/browser/ui/watch_panel.h"
#include "bro/browser/webkit/webkit_choices.h"
#include "build/build_config.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/shell_integration.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/common/chrome_paths_internal.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "components/version_info/version_info.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/hit_test.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/layout/layout_manager.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "ui/views/widget/widget_observer.h"
#include "ui/views/window/native_frame_view_mac.h"
#include "url/gurl.h"

namespace bro {

namespace {

// The window: its panes' names in a bar on top, like macOS's own settings
// (and Arc's), what they hold under it.
constexpr int kWidth = 760;
constexpr int kHeight = 620;
// The traffic lights' band, with the shown pane's name.
constexpr int kTitleBand = 32;
constexpr int kTabHeight = 52;
// Both, 9 px and the hairline under them.
constexpr int kBarHeight = kTitleBand + kTabHeight + 10;
constexpr int kCardWidth = 600;
constexpr gfx::Insets kPaneInsets =
    gfx::Insets::TLBR(24,
                      (kWidth - kCardWidth) / 2,
                      32,
                      (kWidth - kCardWidth) / 2);
// A card's row: 12 px above and below, 14 on the sides.
constexpr gfx::Insets kRowInsets = gfx::Insets::VH(12, 14);
constexpr int kRowGap = 16;
constexpr int kCardRadius = 10;
constexpr int kControlHeight = 24;
constexpr int kControlRadius = 6;

// The mockup's light and dark variables (--win, --side, --card…).
struct Palette {
  SkColor window;
  SkColor bar;
  SkColor sidebar;  // A browser window's, in the choices drawn as one.
  SkColor card;
  SkColor card_ring;
  SkColor text;
  SkColor secondary;
  SkColor tertiary;
  SkColor hair;
  SkColor hover;
  SkColor control;
  SkColor control_ring;
  SkColor control_shadow;
  SkColor field;
  SkColor field_ring;
  SkColor off;
};

constexpr SkColor kDanger = SkColorSetRGB(0xD0, 0x2B, 0x31);  // oklch(.56 .2 25)
constexpr SkColor kGood = SkColorSetRGB(0x33, 0xAC, 0x5A);  // oklch(.66 .16 150)

Palette PaletteFor(bool dark) {
  if (dark) {
    return {
        .window = SkColorSetRGB(0x19, 0x1B, 0x1D),
        .bar = SkColorSetRGB(0x21, 0x23, 0x26),
        .sidebar = SkColorSetRGB(0x21, 0x23, 0x26),
        .card = SkColorSetA(SK_ColorWHITE, 0x0B),
        .card_ring = SkColorSetA(SK_ColorWHITE, 0x12),
        .text = tokens::kTextDark,
        .secondary = tokens::kTextSecondaryDark,
        .tertiary = SkColorSetRGB(0x83, 0x86, 0x8B),
        .hair = tokens::kHairDark,
        .hover = tokens::kHoverDark,
        .control = SkColorSetA(SK_ColorWHITE, 0x21),
        .control_ring = SkColorSetA(SK_ColorWHITE, 0x14),
        .control_shadow = SkColorSetA(SK_ColorBLACK, 0x33),
        .field = SkColorSetA(SK_ColorBLACK, 0x33),
        .field_ring = SkColorSetA(SK_ColorWHITE, 0x1A),
        .off = SkColorSetA(SK_ColorWHITE, 0x29),
    };
  }
  return {
      .window = SkColorSetRGB(0xF6, 0xF7, 0xF8),
      .bar = SkColorSetRGB(0xFC, 0xFC, 0xFD),
      .sidebar = SkColorSetRGB(0xE9, 0xEB, 0xEE),
      .card = SK_ColorWHITE,
      .card_ring = SkColorSetARGB(0x12, 0x1F, 0x22, 0x27),
      .text = tokens::kTextLight,
      .secondary = tokens::kTextSecondaryLight,
      .tertiary = tokens::kTextTertiaryLight,
      .hair = tokens::kHairLight,
      .hover = tokens::kHoverLight,
      .control = SK_ColorWHITE,
      .control_ring = SkColorSetA(SK_ColorBLACK, 0x24),
      .control_shadow = SkColorSetA(SK_ColorBLACK, 0x14),
      .field = SK_ColorWHITE,
      .field_ring = SkColorSetARGB(0x24, 0x1F, 0x22, 0x27),
      .off = SkColorSetARGB(0x29, 0x1F, 0x22, 0x27),
  };
}

// What the drawn views paint with: the theme's palette and the shown
// Space's accent. Owned by the settings view, which repaints on change.
struct Look {
  Palette palette = PaletteFor(false);
  SkColor accent = tokens::kAccentPerso;
};

// gfx::FontList() is the design's 13 px.
gfx::FontList Font(int size,
                   gfx::Font::Weight weight = gfx::Font::Weight::NORMAL) {
  return gfx::FontList().DeriveWithSizeDelta(size - 13).DeriveWithWeight(
      weight);
}

// oklch(0.6 0.13 hue), the hue from the host: the letter tiles standing for
// a site (the mockup's).
SkColor TileColor(std::string_view host) {
  int hue = 0;
  for (char c : host) {
    hue = (hue * 31 + static_cast<unsigned char>(c)) % 360;
  }
  const double radians = hue * M_PI / 180;
  const double a = 0.13 * std::cos(radians);
  const double b = 0.13 * std::sin(radians);
  const double l = std::pow(0.6 + 0.3963377774 * a + 0.2158037573 * b, 3);
  const double m = std::pow(0.6 - 0.1055613458 * a - 0.0638541728 * b, 3);
  const double s = std::pow(0.6 - 0.0894841775 * a - 1.2914855480 * b, 3);
  auto byte = [](double x) {
    x = std::clamp(x, 0.0, 1.0);
    x = x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1 / 2.4) - 0.055;
    return static_cast<U8CPU>(std::lround(x * 255));
  };
  return SkColorSetRGB(
      byte(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s),
      byte(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s),
      byte(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s));
}

// A raised control's face: --ctl, its 0.5 px ring and 1 px shadow.
void PaintControl(gfx::Canvas* canvas,
                  const gfx::RectF& bounds,
                  float radius,
                  const Palette& p) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(p.control);
  flags.setLooper(gfx::CreateShadowDrawLooper(
      {gfx::ShadowValue(gfx::Vector2d(0, 1), 1.5, p.control_shadow)}));
  canvas->DrawRoundRect(bounds, radius, flags);
  flags.setLooper(nullptr);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(0.5f);
  flags.setColor(p.control_ring);
  gfx::RectF ring = bounds;
  ring.Inset(0.25f);
  canvas->DrawRoundRect(ring, radius, flags);
}

void PaintLetterTile(gfx::Canvas* canvas,
                     const gfx::RectF& bounds,
                     std::string_view host,
                     int letter_size) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(TileColor(host));
  canvas->DrawRoundRect(bounds, 4, flags);
  if (host.empty()) {
    return;
  }
  canvas->DrawStringRectWithFlags(
      base::ToUpperASCII(std::u16string(1, host[0])),
      Font(letter_size, gfx::Font::Weight::SEMIBOLD), SK_ColorWHITE,
      gfx::ToEnclosingRect(bounds), gfx::Canvas::TEXT_ALIGN_CENTER);
}

// A label in one of the palette's text colors.
enum class Tone { kText, kSecondary, kTertiary };

class ToneLabel : public views::Label {
  METADATA_HEADER(ToneLabel, views::Label)

 public:
  ToneLabel(const Look* look,
            std::u16string text,
            gfx::FontList font,
            Tone tone)
      : views::Label(std::move(text)), look_(look), tone_(tone) {
    SetFontList(font);
    SetHorizontalAlignment(gfx::ALIGN_LEFT);
    SetAutoColorReadabilityEnabled(false);
    SetSubpixelRenderingEnabled(false);
    Recolor();
  }

  void Recolor() {
    const Palette& p = look_->palette;
    SetEnabledColor(tone_ == Tone::kText        ? p.text
                    : tone_ == Tone::kSecondary ? p.secondary
                                                : p.tertiary);
  }

 private:
  const raw_ptr<const Look> look_;
  const Tone tone_;
};

BEGIN_METADATA(ToneLabel)
END_METADATA

// The hairline between a card's rows, inset 14 px.
class Hairline : public views::View {
  METADATA_HEADER(Hairline, views::View)

 public:
  explicit Hairline(const Look* look) : look_(look) {
    SetPreferredSize(gfx::Size(1, 1));
  }

  void OnPaint(gfx::Canvas* canvas) override {
    canvas->FillRect(gfx::Rect(14, 0, width() - 28, 1), look_->palette.hair);
  }

 private:
  const raw_ptr<const Look> look_;
};

BEGIN_METADATA(Hairline)
END_METADATA

// A card: white (lighter in dark), rounded, a hairline ring; its rows
// separated by hairlines.
// The scrolled pages: as tall as their contents. The scroll view asks with
// its own height as the bound, and a page measured within it came out
// shorter than its cards (the last one cut, its footnote gone).
class Pages : public views::BoxLayoutView {
  METADATA_HEADER(Pages, views::BoxLayoutView)

 public:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return views::BoxLayoutView::CalculatePreferredSize(
        views::SizeBounds(available_size.width(), views::SizeBound()));
  }
};

BEGIN_METADATA(Pages)
END_METADATA

class Card : public views::View {
  METADATA_HEADER(Card, views::View)

 public:
  explicit Card(const Look* look) : look_(look) {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
  }

  // Its rows rebuilt: the pane lays it out again.
  using views::View::PreferredSizeChanged;

  // Adds `row`, after a hairline if it is not the first.
  template <typename T>
  T* AddRow(std::unique_ptr<T> row) {
    if (!children().empty()) {
      AddChildView(std::make_unique<Hairline>(look_));
    }
    return AddChildView(std::move(row));
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const Palette& p = look_->palette;
    gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(p.card);
    canvas->DrawRoundRect(bounds, kCardRadius, flags);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(p.card_ring);
    bounds.Inset(0.5f);
    canvas->DrawRoundRect(bounds, kCardRadius - 0.5f, flags);
  }

 private:
  const raw_ptr<const Look> look_;
};

BEGIN_METADATA(Card)
END_METADATA

// The mockup's switch: 32 × 18, the accent when on, a white knob that
// slides in 150 ms.
class Switch : public views::Button {
  METADATA_HEADER(Switch, views::Button)

 public:
  Switch(const Look* look,
         const std::u16string& name,
         bool on,
         base::RepeatingCallback<void(bool)> changed)
      : views::Button(
            base::BindRepeating(&Switch::Flip, base::Unretained(this))),
        look_(look),
        changed_(std::move(changed)) {
    SetPreferredSize(gfx::Size(32, 18));
    GetViewAccessibility().SetRole(ax::mojom::Role::kSwitch);
    GetViewAccessibility().SetName(name);
    slide_.SetSlideDuration(base::Milliseconds(150));
    slide_.SetTweenType(gfx::Tween::FAST_OUT_SLOW_IN);
    SetOn(on);
    slide_.Reset(on ? 1 : 0);
  }

  void SetOn(bool on) {
    on_ = on;
    GetViewAccessibility().SetCheckedState(
        on ? ax::mojom::CheckedState::kTrue : ax::mojom::CheckedState::kFalse);
    on ? slide_.Show() : slide_.Hide();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const double t = slide_.GetCurrentValue();
    const gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(color_utils::AlphaBlend(look_->accent, look_->palette.off,
                                           static_cast<float>(t)));
    canvas->DrawRoundRect(bounds, bounds.height() / 2, flags);
    flags.setColor(SK_ColorWHITE);
    flags.setLooper(gfx::CreateShadowDrawLooper(
        {gfx::ShadowValue(gfx::Vector2d(0, 1), 2,
                          SkColorSetA(SK_ColorBLACK, 0x38)),
         gfx::ShadowValue(gfx::Vector2d(), 0.5,
                          SkColorSetA(SK_ColorBLACK, 0x0F))}));
    canvas->DrawCircle(gfx::PointF(9 + 14 * t, 9), 7, flags);
  }

  // views::Button (its animation delegate):
  void AnimationProgressed(const gfx::Animation* animation) override {
    SchedulePaint();
  }

 private:
  void Flip() {
    SetOn(!on_);
    changed_.Run(on_);
  }

  const raw_ptr<const Look> look_;
  base::RepeatingCallback<void(bool)> changed_;
  gfx::SlideAnimation slide_{this};
  bool on_ = false;
};

BEGIN_METADATA(Switch)
END_METADATA

// A 24 px push button: raised, its text plain, in the accent or red; or
// filled with the accent ("Ajouter").
class PushButton : public views::Button {
  METADATA_HEADER(PushButton, views::Button)

 public:
  enum class Style { kPlain, kAccent, kDanger, kFilled };

  PushButton(const Look* look,
             std::u16string text,
             PressedCallback pressed,
             Style style = Style::kPlain,
             int min_width = 0)
      : views::Button(std::move(pressed)),
        look_(look),
        style_(style),
        min_width_(min_width) {
    SetText(std::move(text));
  }

  void SetText(std::u16string text) {
    text_ = std::move(text);
    GetViewAccessibility().SetName(text_);
    PreferredSizeChanged();
    SchedulePaint();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int padding = style_ == Style::kFilled ? 14 : 12;
    return gfx::Size(std::max(min_width_, gfx::GetStringWidth(text_, TextFont()) +
                                              2 * padding),
                     kControlHeight);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const Palette& p = look_->palette;
    const gfx::RectF bounds(GetLocalBounds());
    // Off: faded, as the mockup's.
    const bool faded = !GetEnabled();
    if (faded) {
      canvas->SaveLayerAlpha(style_ == Style::kPlain ? 0x99 : 0x73);
    }
    SkColor text_color = p.text;
    if (style_ == Style::kFilled) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(look_->accent);
      flags.setLooper(gfx::CreateShadowDrawLooper(
          {gfx::ShadowValue(gfx::Vector2d(0, 1), 1.5,
                            SkColorSetA(SK_ColorBLACK, 0x1A))}));
      canvas->DrawRoundRect(bounds, kControlRadius, flags);
      text_color = SK_ColorWHITE;
    } else {
      PaintControl(canvas, bounds, kControlRadius, p);
      text_color = style_ == Style::kAccent   ? look_->accent
                   : style_ == Style::kDanger ? kDanger
                   : faded                    ? p.tertiary
                                              : p.text;
    }
    if (GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(p.hover);
      canvas->DrawRoundRect(bounds, kControlRadius, flags);
    }
    canvas->DrawStringRectWithFlags(text_, TextFont(), text_color,
                                    GetLocalBounds(),
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
    if (faded) {
      canvas->Restore();
    }
  }

 private:
  gfx::FontList TextFont() const {
    return Font(13, style_ == Style::kFilled ? gfx::Font::Weight::MEDIUM
                                             : gfx::Font::Weight::NORMAL);
  }

  const raw_ptr<const Look> look_;
  const Style style_;
  const int min_width_;
  std::u16string text_;
};

BEGIN_METADATA(PushButton)
END_METADATA

// The mockup's popup button: the value, then a small accent square with
// up-down chevrons; a color dot before the value for a Space. Pressed, a
// Bro menu of the choices, the chosen one checked.
class PopupButton : public views::Button {
  METADATA_HEADER(PopupButton, views::Button)

 public:
  struct Choice {
    std::u16string label;
    std::optional<SkColor> dot;
  };

  PopupButton(const Look* look,
              const std::u16string& name,
              std::vector<Choice> choices,
              size_t selected,
              int min_width,
              base::RepeatingCallback<void(size_t)> picked)
      : views::Button(
            base::BindRepeating(&PopupButton::Open, base::Unretained(this))),
        look_(look),
        choices_(std::move(choices)),
        selected_(std::min(selected, choices_.size() - 1)),
        min_width_(min_width),
        picked_(std::move(picked)) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kPopUpButton);
    GetViewAccessibility().SetName(name);
    GetViewAccessibility().SetValue(choices_[selected_].label);
  }

  size_t selected() const { return selected_; }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    int widest = 0;
    for (const Choice& choice : choices_) {
      widest = std::max(widest, gfx::GetStringWidth(choice.label, Font(13)));
    }
    return gfx::Size(std::max(min_width_, Lead() + widest + 8 + 16 + 5),
                     kControlHeight);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const Palette& p = look_->palette;
    PaintControl(canvas, gfx::RectF(GetLocalBounds()), kControlRadius, p);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (HasDots()) {
      flags.setColor(choices_[selected_].dot.value_or(look_->accent));
      canvas->DrawCircle(gfx::PointF(9 + 4, height() / 2.0f), 4, flags);
    }
    const gfx::RectF chip(width() - 5 - 16, (height() - 16) / 2.0f, 16, 16);
    const int x = Lead();
    canvas->DrawStringRect(choices_[selected_].label, Font(13), p.text,
                           gfx::Rect(x, 0, chip.x() - 8 - x, height()));
    flags.setColor(look_->accent);
    canvas->DrawRoundRect(chip, 4, flags);
    PaintIcon(canvas, Icon::kUpDown,
              gfx::RectF(chip.x() + 3, chip.y() + 3, 10, 10), SK_ColorWHITE);
  }

 private:
  bool HasDots() const {
    return std::ranges::any_of(
        choices_, [](const Choice& c) { return c.dot.has_value(); });
  }

  // Where the value starts: after the dot (9 + 8 + 7) or 10 px in.
  int Lead() const { return HasDots() ? 24 : 10; }

  void Open() {
    if (BroMenu::ClosedJustNow()) {
      return;
    }
    BroMenu::ShowBelow(
        this,
        base::BindRepeating(
            [](base::WeakPtr<PopupButton> self) {
              BroMenu::Page page;
              if (!self) {
                return page;
              }
              for (size_t i = 0; i < self->choices_.size(); ++i) {
                BroMenu::Item item;
                item.text = self->choices_[i].label;
                item.dot = self->choices_[i].dot;
                item.dot_size = 8;
                item.trailing = i == self->selected_ ? u"✓" : u"";
                item.run = base::BindRepeating(&PopupButton::Pick, self, i);
                page.items.push_back(std::move(item));
              }
              return page;
            },
            weak_factory_.GetWeakPtr()),
        look_->accent);
  }

  void Pick(size_t index) {
    selected_ = index;
    GetViewAccessibility().SetValue(choices_[selected_].label);
    SchedulePaint();
    picked_.Run(index);
  }

  const raw_ptr<const Look> look_;
  std::vector<Choice> choices_;
  size_t selected_;
  const int min_width_;
  base::RepeatingCallback<void(size_t)> picked_;
  base::WeakPtrFactory<PopupButton> weak_factory_{this};
};

BEGIN_METADATA(PopupButton)
END_METADATA

// A small borderless square button with an icon (a chip's or a rule's ×).
class IconButton : public views::Button {
  METADATA_HEADER(IconButton, views::Button)

 public:
  IconButton(const Look* look,
             Icon icon,
             int size,
             int icon_size,
             float radius,
             const std::u16string& name,
             PressedCallback pressed)
      : views::Button(std::move(pressed)),
        look_(look),
        icon_(icon),
        icon_size_(icon_size),
        radius_(radius) {
    SetPreferredSize(gfx::Size(size, size));
    GetViewAccessibility().SetName(name);
    SetTooltipText(name);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const Palette& p = look_->palette;
    const bool hot = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (hot) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(p.hover);
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), radius_, flags);
    }
    const float x = (width() - icon_size_) / 2.0f;
    const float y = (height() - icon_size_) / 2.0f;
    PaintIcon(canvas, icon_, gfx::RectF(x, y, icon_size_, icon_size_),
              hot ? p.text : p.tertiary);
  }

 private:
  const raw_ptr<const Look> look_;
  const Icon icon_;
  const int icon_size_;
  const float radius_;
};

BEGIN_METADATA(IconButton)
END_METADATA

// Its children in lines, wrapping at the view's width (the blocked sites'
// chips, a sentence with key caps); `width` when the view has none yet.
class FlowLayout : public views::LayoutManager {
 public:
  FlowLayout(int gap, int line_gap, int width)
      : gap_(gap), line_gap_(line_gap), width_(width) {}

  void Layout(views::View* host) override {
    Place(host, host->GetContentsBounds().width(), /*apply=*/true);
  }

  gfx::Size GetPreferredSize(const views::View* host) const override {
    return gfx::Size(width_, GetPreferredHeightForWidth(host, width_));
  }

  gfx::Size GetPreferredSize(
      const views::View* host,
      const views::SizeBounds& available_size) const override {
    const int width = available_size.width().is_bounded()
                          ? available_size.width().value()
                          : width_;
    return gfx::Size(width, GetPreferredHeightForWidth(host, width));
  }

  int GetPreferredHeightForWidth(const views::View* host,
                                 int width) const override {
    const gfx::Insets insets = host->GetInsets();
    return Place(const_cast<views::View*>(host), width - insets.width(),
                 /*apply=*/false) +
           insets.height();
  }

 private:
  // Lays the children out in `width`, each centered on its line's height;
  // returns the height used.
  int Place(views::View* host, int width, bool apply) const {
    const gfx::Insets insets = host->GetInsets();
    int x = 0, y = 0, line_height = 0;
    std::vector<std::pair<views::View*, gfx::Rect>> line;
    auto flush = [&] {
      if (apply) {
        for (auto& [view, rect] : line) {
          rect.set_y(y + (line_height - rect.height()) / 2);
          rect.Offset(insets.left(), insets.top());
          view->SetBoundsRect(rect);
        }
      }
      line.clear();
    };
    for (views::View* child : host->children()) {
      if (!child->GetVisible()) {
        continue;
      }
      gfx::Size size = child->GetPreferredSize();
      size.set_width(std::min(size.width(), width));
      if (x > 0 && x + size.width() > width) {
        flush();
        y += line_height + line_gap_;
        x = 0;
        line_height = 0;
      }
      line.emplace_back(child, gfx::Rect(x, 0, size.width(), size.height()));
      x += size.width() + gap_;
      line_height = std::max(line_height, size.height());
    }
    flush();
    return y + line_height;
  }

  const int gap_;
  const int line_gap_;
  const int width_;
};

// A view of wrapping lines (FlowLayout).
class FlowView : public views::View {
  METADATA_HEADER(FlowView, views::View)

 public:
  FlowView(int gap, int line_gap, int width) {
    SetLayoutManager(std::make_unique<FlowLayout>(gap, line_gap, width));
  }

  // Its children changed: the pane lays it out again.
  using views::View::PreferredSizeChanged;
};

BEGIN_METADATA(FlowView)
END_METADATA

// One of Bro's icons (app_icon.h), its name under it; the chosen one has a
// ring.
class IconChoice : public views::Button {
  METADATA_HEADER(IconChoice, views::Button)

 public:
  IconChoice(const Look* look,
             const AppIcon& icon,
             bool chosen,
             bool locked,
             PressedCallback pressed)
      : views::Button(std::move(pressed)),
        look_(look),
        id_(icon.id),
        name_(Tr(icon.name)),
        image_(AppIconImage(icon.id, kImageSize)) {
    SetPreferredSize(gfx::Size(kWidth, kHeight));
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    SetLocked(locked);
    SetChosen(chosen);
  }

  const std::string& id() const { return id_; }
  bool locked() const { return locked_; }

  void SetLocked(bool locked) {
    locked_ = locked;
    GetViewAccessibility().SetName(locked ? Tr(u"$1, à débloquer", {name_})
                                          : name_);
    SetTooltipText(locked ? Tr(u"Invitez quelqu’un pour la débloquer")
                          : std::u16string());
    SchedulePaint();
  }

  void SetChosen(bool chosen) {
    chosen_ = chosen;
    GetViewAccessibility().SetCheckedState(
        chosen ? ax::mojom::CheckedState::kTrue
               : ax::mojom::CheckedState::kFalse);
    SchedulePaint();
  }

  void StateChanged(ButtonState old_state) override { SchedulePaint(); }
  void OnFocus() override {
    views::Button::OnFocus();
    SchedulePaint();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const Palette& p = look_->palette;
    gfx::RectF tile(0, 0, kWidth, kWidth);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (!chosen_ && (GetState() == STATE_HOVERED ||
                     GetState() == STATE_PRESSED)) {
      flags.setColor(p.hover);
      canvas->DrawRoundRect(tile, kTileRadius, flags);
    }
    cc::PaintFlags image_flags;
    image_flags.setAlphaf(locked_ ? 0.45f : 1.0f);
    canvas->DrawImageInt(image_, (kWidth - kImageSize) / 2,
                         (kWidth - kImageSize) / 2, image_flags);
    if (locked_) {
      // The lock, over the icon's corner.
      const gfx::RectF badge(kWidth - 24, kWidth - 24, 20, 20);
      // Opaque: the card lets the window through in the dark.
      const SkColor paper =
          color_utils::GetResultingPaintColor(p.card, p.window);
      flags.setColor(paper);
      canvas->DrawCircle(badge.CenterPoint(), 11, flags);
      flags.setColor(p.text);
      canvas->DrawCircle(badge.CenterPoint(), 9, flags);
      gfx::RectF lock = badge;
      lock.Inset(4.5f);
      PaintIcon(canvas, Icon::kLock, lock, paper);
    }
    if (chosen_ || HasFocus()) {
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(2);
      flags.setColor(chosen_ ? look_->accent
                             : SkColorSetA(look_->accent, 0x80));
      tile.Inset(1);
      canvas->DrawRoundRect(tile, kTileRadius - 1, flags);
    }
    canvas->DrawStringRectWithFlags(
        name_, Font(11), chosen_ ? p.text : p.secondary,
        gfx::Rect(0, kWidth + 4, kWidth, kHeight - kWidth - 4),
        gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 private:
  static constexpr int kWidth = 68;
  static constexpr int kHeight = 88;
  static constexpr int kImageSize = 60;
  static constexpr int kTileRadius = 16;

  const raw_ptr<const Look> look_;
  const std::string id_;
  const std::u16string name_;
  const gfx::ImageSkia image_;
  bool chosen_ = false;
  bool locked_ = false;
};

BEGIN_METADATA(IconChoice)
END_METADATA

// A choice shown as a small window, its name under it; the chosen one has a
// ring.
class TileChoice : public views::Button {
  METADATA_HEADER(TileChoice, views::Button)

 public:
  static constexpr int kTileRadius = 12;

  TileChoice(const Look* look,
             std::u16string name,
             const gfx::Size& tile,
             PressedCallback pressed)
      : views::Button(std::move(pressed)),
        look_(look),
        name_(std::move(name)),
        tile_(tile) {
    motion::FadeHover(this);
    SetPreferredSize(gfx::Size(tile.width(), tile.height() + 24));
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    GetViewAccessibility().SetName(name_);
    ring_.SetSlideDuration(base::Milliseconds(150));
  }

  void SetChosen(bool chosen) {
    if (GetWidget() && chosen != chosen_) {
      chosen ? ring_.Show() : ring_.Hide();
    } else {
      ring_.Reset(chosen ? 1 : 0);
    }
    chosen_ = chosen;
    GetViewAccessibility().SetCheckedState(
        chosen ? ax::mojom::CheckedState::kTrue
               : ax::mojom::CheckedState::kFalse);
    SchedulePaint();
  }

  // views::Button:
  void StateChanged(ButtonState old_state) override { SchedulePaint(); }
  void OnFocus() override {
    views::Button::OnFocus();
    SchedulePaint();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const Palette& p = look_->palette;
    gfx::RectF tile(0, 0, width(), tile_.height());
    const double lit =
        GetState() == STATE_PRESSED ? 1 : hover_animation().GetCurrentValue();
    if (lit > 0 && !chosen_) {
      Fill(canvas, tile, kTileRadius, motion::Part(p.hover, lit));
    }
    PaintTile(canvas, tile);
    const double ring = ring_.GetCurrentValue();
    if (ring > 0 || HasFocus()) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(2);
      flags.setColor(
          motion::Part(look_->accent, HasFocus() ? std::max(ring, 0.5) : ring));
      tile.Inset(1);
      canvas->DrawRoundRect(tile, kTileRadius - 1, flags);
    }
    canvas->DrawStringRectWithFlags(
        name_, Font(12), chosen_ ? p.text : p.secondary,
        gfx::Rect(0, tile_.height() + 5, width(), 19),
        gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 protected:
  virtual void PaintTile(gfx::Canvas* canvas, const gfx::RectF& tile) = 0;

  const Look& look() const { return *look_; }

  static void Fill(gfx::Canvas* canvas,
                   const gfx::RectF& bounds,
                   float radius,
                   SkColor color) {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(color);
    canvas->DrawRoundRect(bounds, radius, flags);
  }

 private:
  const raw_ptr<const Look> look_;
  const std::u16string name_;
  const gfx::Size tile_;
  gfx::SlideAnimation ring_{this};
  bool chosen_ = false;
};

BEGIN_METADATA(TileChoice)
END_METADATA

// Light, dark, or as macOS (appearance.h): a window of each, or of both.
class ThemeChoice : public TileChoice {
  METADATA_HEADER(ThemeChoice, TileChoice)

 public:
  ThemeChoice(const Look* look,
              Appearance appearance,
              std::u16string name,
              int width,
              PressedCallback pressed)
      : TileChoice(look,
                   std::move(name),
                   gfx::Size(width, 84),
                   std::move(pressed)),
        appearance_(appearance) {}

  Appearance appearance() const { return appearance_; }

 protected:
  void PaintTile(gfx::Canvas* canvas, const gfx::RectF& tile) override {
    gfx::RectF window = tile;
    window.Inset(gfx::InsetsF::VH(10, 12));
    if (appearance_ != Appearance::kSystem) {
      PaintWindow(canvas, window, appearance_ == Appearance::kDark);
      return;
    }
    PaintWindow(canvas, window, /*dark=*/false);
    gfx::ScopedCanvas scoped(canvas);
    gfx::RectF right = window;
    right.Inset(gfx::InsetsF::TLBR(0, window.width() / 2, 0, 0));
    canvas->ClipRect(right);
    PaintWindow(canvas, window, /*dark=*/true);
  }

 private:
  // Its sidebar, two tabs, its page: the same in both.
  void PaintWindow(gfx::Canvas* canvas, const gfx::RectF& window, bool dark) {
    const Palette p = PaletteFor(dark);
    Fill(canvas, window, 7,
         color_utils::AlphaBlend(look().accent, p.sidebar, 0.16f));
    const SkColor ink = dark ? SK_ColorWHITE : SK_ColorBLACK;
    constexpr float kSide = 38;
    Fill(canvas, gfx::RectF(window.x() + 6, window.y() + 9, kSide - 12, 7),
         2.5f, look().accent);
    for (int i = 0; i < 2; ++i) {
      Fill(canvas,
           gfx::RectF(window.x() + 6, window.y() + 22 + i * 10,
                      kSide - 12 - i * 8, 4),
           2, SkColorSetA(ink, 0x38));
    }
    const gfx::RectF page(window.x() + kSide, window.y() + 4,
                          window.width() - kSide - 4, window.height() - 8);
    Fill(canvas, page, 5, dark ? p.window : SK_ColorWHITE);
    for (int i = 0; i < 3; ++i) {
      Fill(canvas,
           gfx::RectF(page.x() + 9, page.y() + 11 + i * 11,
                      (page.width() - 18) * (i == 2 ? 0.55f : 1), 4.5f),
           2.25f, SkColorSetA(ink, 0x26));
    }
  }

  const Appearance appearance_;
};

BEGIN_METADATA(ThemeChoice)
END_METADATA

// Where the address is: on top of the page, or in the sidebar.
class AddressChoice : public TileChoice {
  METADATA_HEADER(AddressChoice, TileChoice)

 public:
  AddressChoice(const Look* look,
                bool on_page,
                std::u16string name,
                int width,
                PressedCallback pressed)
      : TileChoice(look,
                   std::move(name),
                   gfx::Size(width, 92),
                   std::move(pressed)),
        on_page_(on_page) {}

  bool on_page() const { return on_page_; }

 protected:
  void PaintTile(gfx::Canvas* canvas, const gfx::RectF& tile) override {
    const Palette& p = look().palette;
    const SkColor accent = look().accent;
    // The window, its sidebar with two tabs, its page.
    gfx::RectF window = tile;
    window.Inset(gfx::InsetsF::VH(10, 12));
    Fill(canvas, window, 7, SkColorSetA(accent, 0x38));
    const float x = window.x();
    const float y = window.y();
    for (int i = 0; i < 3; ++i) {
      Fill(canvas, gfx::RectF(x + 7 + i * 6, y + 7, 4, 4), 2,
           SkColorSetA(p.text, 0x40));
    }
    constexpr float kSide = 58;
    float row = y + 17;
    if (!on_page_) {
      Fill(canvas, gfx::RectF(x + 6, row, kSide - 12, 9), 3, accent);
      row += 14;
    }
    for (int i = 0; i < 2; ++i) {
      Fill(canvas, gfx::RectF(x + 6, row + i * 10, kSide - 12 - i * 10, 5),
           2.5f, SkColorSetA(p.text, 0x30));
    }
    const gfx::RectF page(x + kSide, y + 4, window.width() - kSide - 4,
                          window.height() - 8);
    Fill(canvas, page, 5, p.window);
    float line = page.y() + 10;
    if (on_page_) {
      constexpr float kField = 56;
      Fill(canvas,
           gfx::RectF(page.CenterPoint().x() - kField / 2, page.y() + 4, kField,
                      9),
           3, accent);
      Fill(canvas, gfx::RectF(page.x(), page.y() + 17, page.width(), 1), 0,
           SkColorSetA(p.text, 0x1C));
      line += 15;
    }
    for (int i = 0; i < 2; ++i) {
      Fill(canvas,
           gfx::RectF(page.x() + 10, line + i * 10,
                      (page.width() - 20) * (i == 0 ? 0.8f : 0.55f), 5),
           2.5f, SkColorSetA(p.text, 0x20));
    }
  }

 private:
  const bool on_page_;
};

BEGIN_METADATA(AddressChoice)
END_METADATA

// A key cap, as in the mockup's shortcut: ⌃ ⇧ F.
class KeyCap : public views::View {
  METADATA_HEADER(KeyCap, views::View)

 public:
  KeyCap(const Look* look, std::u16string key)
      : look_(look), key_(std::move(key)) {
    SetPreferredSize(
        gfx::Size(std::max(18, gfx::GetStringWidth(key_, Font(11)) + 8), 18));
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const Palette& p = look_->palette;
    gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(p.hover);
    canvas->DrawRoundRect(bounds, 4, flags);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(0.5f);
    flags.setColor(p.hair);
    bounds.Inset(0.25f);
    canvas->DrawRoundRect(bounds, 4, flags);
    canvas->DrawStringRectWithFlags(key_, Font(11), p.text, GetLocalBounds(),
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 private:
  const raw_ptr<const Look> look_;
  const std::u16string key_;
};

BEGIN_METADATA(KeyCap)
END_METADATA

// A blocked site: its letter tile, its host, a × to remove it.
class SiteChip : public views::View {
  METADATA_HEADER(SiteChip, views::View)

 public:
  SiteChip(const Look* look,
           const std::string& host,
           views::Button::PressedCallback remove)
      : look_(look), host_(host) {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal,
        gfx::Insets::TLBR(0, 6 + 14 + 6, 0, 3), 6));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    AddChildView(std::make_unique<ToneLabel>(look, base::UTF8ToUTF16(host),
                                             Font(12), Tone::kText));
    AddChildView(std::make_unique<IconButton>(
        look, Icon::kX, 18, 10, 5, Tr(u"Retirer $1", {base::UTF8ToUTF16(host)}),
        std::move(remove)));
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(views::View::CalculatePreferredSize({}).width(), 26);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(look_->palette.hover);
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 7, flags);
    PaintLetterTile(canvas, gfx::RectF(6, 6, 14, 14), host_, 9);
  }

 private:
  const raw_ptr<const Look> look_;
  const std::string host_;
};

BEGIN_METADATA(SiteChip)
END_METADATA

// A field drawn as the mockup's: rounded, a hairline ring around a
// borderless textfield. `chip`: the blocked sites' "Ajouter un site", a
// plus before the field and a lighter ring.
class FieldBox : public views::View {
  METADATA_HEADER(FieldBox, views::View)

 public:
  FieldBox(const Look* look,
           const std::u16string& placeholder,
           int font_size,
           int height,
           bool chip,
           views::TextfieldController* controller)
      : look_(look), chip_(chip), height_(height) {
    SetLayoutManager(std::make_unique<views::FillLayout>());
    SetBorder(views::CreateEmptyBorder(
        chip ? gfx::Insets::TLBR(0, 6 + 12 + 4, 0, 4) : gfx::Insets::VH(0, 8)));
    field_ = AddChildView(std::make_unique<views::Textfield>());
    field_->SetBorder(nullptr);
    field_->SetBackgroundEnabled(false);
    field_->SetFontList(Font(font_size));
    field_->SetPlaceholderText(placeholder);
    field_->GetViewAccessibility().SetName(placeholder);
    field_->set_controller(controller);
  }

  views::Textfield* field() { return field_; }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(chip_ ? 6 + 12 + 4 + 110 + 4 : 120, height_);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const Palette& p = look_->palette;
    gfx::RectF bounds(GetLocalBounds());
    const float radius = chip_ ? 7 : kControlRadius;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (!chip_) {
      flags.setColor(p.field);
      canvas->DrawRoundRect(bounds, radius, flags);
    }
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(chip_ ? p.hair : p.field_ring);
    bounds.Inset(0.5f);
    canvas->DrawRoundRect(bounds, radius - 0.5f, flags);
    if (chip_) {
      PaintIcon(canvas, Icon::kPlus,
                gfx::RectF(6, (height() - 12) / 2.0f, 12, 12), p.tertiary);
    }
  }

 private:
  const raw_ptr<const Look> look_;
  const bool chip_;
  const int height_;
  raw_ptr<views::Textfield> field_ = nullptr;
};

BEGIN_METADATA(FieldBox)
END_METADATA

// A rule's target: a pill tinted with the Space's color, its dot and name.
class SpacePill : public views::View {
  METADATA_HEADER(SpacePill, views::View)

 public:
  SpacePill(const Look* look, std::u16string name, SkColor color)
      : look_(look), name_(std::move(name)), color_(color) {
    SetPreferredSize(
        gfx::Size(7 + 8 + 6 + gfx::GetStringWidth(name_, Font(12)) + 9, 22));
  }

  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetA(color_, 0x24));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), height() / 2.0f,
                          flags);
    flags.setColor(color_);
    canvas->DrawCircle(gfx::PointF(7 + 4, height() / 2.0f), 4, flags);
    canvas->DrawStringRect(name_, Font(12), look_->palette.text,
                           gfx::Rect(7 + 8 + 6, 0, width() - 21, height()));
  }

 private:
  const raw_ptr<const Look> look_;
  const std::u16string name_;
  const SkColor color_;
};

BEGIN_METADATA(SpacePill)
END_METADATA

// The sync's status light.
class Dot : public views::View {
  METADATA_HEADER(Dot, views::View)

 public:
  Dot() { SetPreferredSize(gfx::Size(7, 7)); }

  void SetColor(SkColor color) {
    color_ = color;
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(color_);
    canvas->DrawCircle(gfx::PointF(3.5f, 3.5f), 3.5f, flags);
  }

 private:
  SkColor color_ = SK_ColorGRAY;
};

BEGIN_METADATA(Dot)
END_METADATA

// A rule's site: its letter tile.
class LetterTile : public views::View {
  METADATA_HEADER(LetterTile, views::View)

 public:
  explicit LetterTile(std::string host) : host_(std::move(host)) {
    SetPreferredSize(gfx::Size(16, 16));
  }

  void OnPaint(gfx::Canvas* canvas) override {
    PaintLetterTile(canvas, gfx::RectF(GetLocalBounds()), host_, 10);
  }

 private:
  const std::string host_;
};

BEGIN_METADATA(LetterTile)
END_METADATA

// An icon alone (a rule's arrow).
class IconView : public views::View {
  METADATA_HEADER(IconView, views::View)

 public:
  IconView(const Look* look, Icon icon, int size) : look_(look), icon_(icon) {
    SetPreferredSize(gfx::Size(size, size));
  }

  void OnPaint(gfx::Canvas* canvas) override {
    PaintIcon(canvas, icon_, gfx::RectF(GetLocalBounds()),
              look_->palette.tertiary);
  }

 private:
  const raw_ptr<const Look> look_;
  const Icon icon_;
};

BEGIN_METADATA(IconView)
END_METADATA

// A pane in the bar: its icon over its name, in the accent on a tile when
// shown.
class TabButton : public views::Button {
  METADATA_HEADER(TabButton, views::Button)

 public:
  TabButton(const Look* look,
            Icon icon,
            std::u16string label,
            PressedCallback pressed)
      : views::Button(std::move(pressed)),
        look_(look),
        icon_(icon),
        label_(std::move(label)) {
    motion::FadeHover(this);
    SetPreferredSize(gfx::Size(
        std::max(60, gfx::GetStringWidth(label_, Font(11)) + 22), kTabHeight));
    GetViewAccessibility().SetRole(ax::mojom::Role::kTab);
    GetViewAccessibility().SetName(label_);
  }

  void SetSelected(bool selected) {
    selected_ = selected;
    GetViewAccessibility().SetIsSelected(selected);
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const Palette& p = look_->palette;
    // Where one is, a hint of the Space's color; under the pointer, a gray
    // one and a stronger ink.
    const double lit =
        GetState() == STATE_PRESSED ? 1 : hover_animation().GetCurrentValue();
    const SkColor fill =
        selected_ ? SkColorSetA(look_->accent, IsDarkTheme(this) ? 0x33 : 0x1C)
                  : motion::Part(p.hover, lit);
    if (selected_ || lit > 0) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(fill);
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 12, flags);
    }
    // The Space's color, as dark or light as small text needs.
    const SkColor ink =
        selected_ ? color_utils::BlendForMinContrast(
                        look_->accent,
                        color_utils::GetResultingPaintColor(fill, p.bar))
                        .color
                  : gfx::Tween::ColorValueBetween(lit, p.secondary, p.text);
    PaintIcon(canvas, icon_, gfx::RectF((width() - 20) / 2.0f, 7, 20, 20), ink);
    canvas->DrawStringRectWithFlags(
        label_, Font(11), ink, gfx::Rect(0, 30, width(), 16),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  const raw_ptr<const Look> look_;
  const Icon icon_;
  const std::u16string label_;
  bool selected_ = false;
};

BEGIN_METADATA(TabButton)
END_METADATA

// A card's row that opens a page of its own: what it holds, how many, and a
// chevron.
class OpenRow : public views::Button {
  METADATA_HEADER(OpenRow, views::Button)

 public:
  OpenRow(const Look* look,
          std::u16string title,
          std::u16string detail,
          PressedCallback pressed)
      : views::Button(std::move(pressed)), look_(look) {
    motion::FadeHover(this);
    GetViewAccessibility().SetName(title);
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, kRowInsets, 8));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    auto* texts = AddChildView(std::make_unique<views::BoxLayoutView>());
    texts->SetOrientation(views::BoxLayout::Orientation::kVertical);
    texts->SetBetweenChildSpacing(2);
    texts->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    texts->SetCanProcessEventsWithinSubtree(false);
    layout->SetFlexForView(texts, 1);
    constexpr int kTextWidth = kCardWidth - 28 - 64;
    auto* name = texts->AddChildView(std::make_unique<ToneLabel>(
        look, std::move(title), Font(13), Tone::kText));
    name->SetMultiLine(true);
    name->SetMaximumWidth(kTextWidth);
    if (!detail.empty()) {
      auto* label = texts->AddChildView(std::make_unique<ToneLabel>(
          look, std::move(detail), Font(12), Tone::kSecondary));
      label->SetMultiLine(true);
      label->SetLineHeight(16);
      label->SetMaximumWidth(kTextWidth);
    }
    count_ = AddChildView(
        std::make_unique<ToneLabel>(look, u"", Font(13), Tone::kTertiary));
    count_->SetCanProcessEventsWithinSubtree(false);
    count_->SetVisible(false);
    auto* chevron =
        AddChildView(std::make_unique<IconView>(look, Icon::kChevron, 12));
    chevron->SetCanProcessEventsWithinSubtree(false);
  }

  // How many it holds; none, nothing.
  void SetCount(size_t count) {
    count_->SetText(base::NumberToString16(count));
    count_->SetVisible(count > 0);
    InvalidateLayout();
  }

  // views::Button:
  void OnPaintBackground(gfx::Canvas* canvas) override {
    const double lit =
        GetState() == STATE_PRESSED ? 1 : hover_animation().GetCurrentValue();
    if (lit > 0) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(motion::Part(look_->palette.hover, lit));
      gfx::RectF bounds(GetLocalBounds());
      bounds.Inset(4);
      canvas->DrawRoundRect(bounds, kCardRadius - 4, flags);
    }
  }

 private:
  const raw_ptr<const Look> look_;
  raw_ptr<ToneLabel> count_ = nullptr;
};

BEGIN_METADATA(OpenRow)
END_METADATA

// The bar on top: its color, a hairline under it.
class TopBar : public views::View {
  METADATA_HEADER(TopBar, views::View)

 public:
  explicit TopBar(const Look* look) : look_(look) {}

  void OnPaint(gfx::Canvas* canvas) override {
    canvas->DrawColor(look_->palette.bar);
    canvas->FillRect(gfx::Rect(0, height() - 1, width(), 1),
                     look_->palette.hair);
  }

 private:
  const raw_ptr<const Look> look_;
};

BEGIN_METADATA(TopBar)
END_METADATA

class SettingsView : public views::View,
                     public views::TextfieldController,
                     public ImportPanel::Host {
  METADATA_HEADER(SettingsView, views::View)

 public:
  explicit SettingsView(SpacesController* controller)
      : controller_(controller->GetWeakPtr()) {
    look_.accent = spaces::AccentColor(controller->active_space().hue);
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical));

    // The bar: the shown pane's name between the traffic lights, then all.
    auto* bar = AddChildView(std::make_unique<TopBar>(&look_));
    bar->SetPreferredSize(gfx::Size(kWidth, kBarHeight));
    bar->SetLayoutManager(std::make_unique<views::BoxLayout>(
                              views::BoxLayout::Orientation::kVertical))
        ->set_cross_axis_alignment(
            views::BoxLayout::CrossAxisAlignment::kCenter);
    title_ = bar->AddChildView(std::make_unique<ToneLabel>(
        &look_, std::u16string(), Font(13, gfx::Font::Weight::SEMIBOLD),
        Tone::kText));
    title_->SetLineHeight(kTitleBand);
    tabs_ = bar->AddChildView(std::make_unique<views::BoxLayoutView>());
    tabs_->SetBetweenChildSpacing(10);
    tabs_->GetViewAccessibility().SetRole(ax::mojom::Role::kTabList);
    tabs_->GetViewAccessibility().SetName(Tr(u"Réglages de Bro"));

    // The panes, one shown, scrolling if taller than the window.
    scroll_ = AddChildView(std::make_unique<views::ScrollView>());
    scroll_->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    // Scrolls, but without a bar eating the pane's right margin (none in the
    // mockup).
    scroll_->SetVerticalScrollBarMode(
        views::ScrollView::ScrollBarMode::kHiddenButEnabled);
    scroll_->SetDrawOverflowIndicator(false);
    scroll_->SetPreferredSize(gfx::Size(kWidth, kHeight - kBarHeight));
    // The window is taller than asked by its title bar.
    layout->SetFlexForView(scroll_, 1);
    pages_ = scroll_->SetContents(std::make_unique<Pages>());
    // The pages at their own height, measured again when a row changes
    // (otherwise they kept a stale one).
    scroll_->SetUseContentsPreferredSize(true);
    pages_->SetOrientation(views::BoxLayout::Orientation::kVertical);
    pages_->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    PrefService* prefs = controller->profile()->GetPrefs();
    pref_change_registrar_.Init(prefs);
    // What one looks for by what it changes; what is rarely touched, or a
    // list, has a page of its own (SubPage()), a click further.
    BuildGeneral(prefs);
    BuildAppearance(prefs);
    BuildTabs(prefs);
    BuildSites(prefs);
    BuildIntelligence(prefs);
    BuildFocus(prefs);
    BuildShortcuts();
    BuildICloud();
    // The card's answer while the window is open (cookie_consent.h).
    pref_change_registrar_.Add(
        spaces::kCookieAutoAcceptPref,
        base::BindRepeating(
            [](SettingsView* self, PrefService* prefs) {
              self->cookies_switch_->SetOn(
                  prefs->GetBoolean(spaces::kCookieAutoAcceptPref));
            },
            base::Unretained(this), prefs));
    // Development aid (screenshots): --bro-settings-pane=N shows pane N.
    int pane = 0;
    base::StringToInt(base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                          "bro-settings-pane"),
                      &pane);
    Show(static_cast<size_t>(
        std::clamp<int>(pane, 0, static_cast<int>(shown_pages_.size()) - 1)));
  }

  // Filters typed and not saved are kept too.
  ~SettingsView() override {
    adblock_subscription_ = {};
    SaveFilters();
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(kWidth, kHeight);
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    look_.palette = PaletteFor(IsDarkTheme(this));
    scroll_->SetBackgroundColor(look_.palette.window);
    pages_->SetBackground(views::CreateSolidBackground(look_.palette.window));
    if (sync_dot_) {
      UpdateSync();
    }
    // The children saw the change first: they take the new palette now.
    Refresh(this);
    refresh_shortcuts_.Run();
  }

  void ShowPage(SettingsPage page) {
    if (page != SettingsPage::kAppIcon) {
      Show(places_.at(page));
      return;
    }
    Show(places_.at(SettingsPage::kAppearance));
    // Where it is, once the page is laid out.
    GetWidget()->LayoutRootViewIfNecessary();
    app_icon_group_->ScrollViewToVisible();
  }

  // A view in the window's bar that a click should not drag the
  // window from.
  bool IsInteractiveAt(const gfx::Point& point) {
    for (views::View* view = GetEventHandlerForPoint(point); view;
         view = view->parent()) {
      if (views::IsViewClass<views::Button>(view) ||
          views::IsViewClass<views::Textfield>(view)) {
        return true;
      }
    }
    return false;
  }

  // views::TextfieldController: Return adds the site or the rule.
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& key_event) override {
    if (key_event.type() != ui::EventType::kKeyPressed ||
        key_event.key_code() != ui::VKEY_RETURN) {
      return false;
    }
    if (sender == add_site_->field()) {
      AddBlockedSite();
    } else if (sender == rule_site_->field()) {
      AddRule();
    } else if (sender == new_profile_->field()) {
      AddProfile();
    } else {
      // A profile's name.
      EndProfileRename();
    }
    return true;
  }

  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override {
    if (sender == rule_site_->field()) {
      add_rule_->SetEnabled(
          !spaces::NormalizeSite(base::UTF16ToUTF8(new_contents)).empty());
    } else if (sender == new_profile_->field()) {
      add_profile_->SetEnabled(!Trimmed(new_contents).empty());
    }
  }

 private:
  static void Refresh(views::View* view) {
    if (auto* label = views::AsViewClass<ToneLabel>(view)) {
      label->Recolor();
    }
    view->SchedulePaint();
    for (views::View* child : view->children()) {
      Refresh(child);
    }
  }

  // MARK: Building blocks.

  // A pane: its button in the bar, its groups 24 px apart.
  views::BoxLayoutView* Page(Icon icon, std::u16string title) {
    const size_t index = shown_pages_.size();
    rows_.push_back(tabs_->AddChildView(std::make_unique<TabButton>(
        &look_, icon, title,
        base::BindRepeating(&SettingsView::Show, base::Unretained(this),
                            index))));
    titles_.push_back(std::move(title));
    pane_ = index;
    views::BoxLayoutView* page = AddPage();
    shown_pages_.push_back({.view = page, .row = rows_.size() - 1});
    return page;
  }

  // A page opened from a row of the pane being built (OpensRow()), back to
  // it by the arrow at its title.
  views::BoxLayoutView* SubPage(std::u16string title) {
    views::BoxLayoutView* page = AddPage();
    shown_pages_.push_back(
        {.view = page, .row = rows_.size() - 1, .parent = pane_});
    auto* head = page->AddChildView(std::make_unique<views::BoxLayoutView>());
    head->SetBetweenChildSpacing(6);
    head->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    // Its icon in line with the cards' edge.
    head->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, -6, 0, 0));
    head->AddChildView(std::make_unique<IconButton>(
        &look_, Icon::kBack, 28, 16, 7, Tr(u"Retour"),
        base::BindRepeating(&SettingsView::Show, base::Unretained(this),
                            pane_)));
    auto* label = head->AddChildView(std::make_unique<ToneLabel>(
        &look_, std::move(title), Font(17, gfx::Font::Weight::SEMIBOLD),
        Tone::kText));
    label->SetLineHeight(28);
    return page;
  }

  views::BoxLayoutView* AddPage() {
    auto* page = pages_->AddChildView(std::make_unique<views::BoxLayoutView>());
    page->SetOrientation(views::BoxLayout::Orientation::kVertical);
    page->SetInsideBorderInsets(kPaneInsets);
    page->SetBetweenChildSpacing(24);
    page->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    return page;
  }

  // The row opening the last page built.
  OpenRow* OpensRow(Card* card,
                    std::u16string title,
                    std::u16string detail = {}) {
    return card->AddRow(std::make_unique<OpenRow>(
        &look_, std::move(title), std::move(detail),
        base::BindRepeating(&SettingsView::Show, base::Unretained(this),
                            shown_pages_.size() - 1)));
  }

  // A group: a header if any, its cards 8 px apart, a footnote.
  views::BoxLayoutView* Group(views::View* page, std::u16string header = {}) {
    auto* group = page->AddChildView(std::make_unique<views::BoxLayoutView>());
    group->SetOrientation(views::BoxLayout::Orientation::kVertical);
    group->SetBetweenChildSpacing(8);
    group->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    if (!header.empty()) {
      auto* label = group->AddChildView(std::make_unique<ToneLabel>(
          &look_, std::move(header), Font(13, gfx::Font::Weight::SEMIBOLD),
          Tone::kText));
      label->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(0, 2)));
    }
    return group;
  }

  Card* AddCard(views::View* group) {
    return group->AddChildView(std::make_unique<Card>(&look_));
  }

  ToneLabel* Footnote(views::View* group, std::u16string text) {
    auto* label = group->AddChildView(std::make_unique<ToneLabel>(
        &look_, std::move(text), Font(12), Tone::kSecondary));
    label->SetMultiLine(true);
    label->SetLineHeight(16);
    label->SetMaximumWidth(kCardWidth - 4);
    label->SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(2, 2, 0, 2)));
    return label;
  }

  // A row: a title and a detail line on the left, `trailing` on the right.
  // Returns the detail line (a status shows there).
  ToneLabel* Row(Card* card,
                 std::u16string title,
                 std::u16string detail,
                 std::unique_ptr<views::View> trailing) {
    auto row = std::make_unique<views::BoxLayoutView>();
    row->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
    row->SetInsideBorderInsets(kRowInsets);
    row->SetBetweenChildSpacing(kRowGap);
    row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    auto* texts = row->AddChildView(std::make_unique<views::BoxLayoutView>());
    texts->SetOrientation(views::BoxLayout::Orientation::kVertical);
    texts->SetBetweenChildSpacing(2);
    texts->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    row->SetFlexForView(texts, 1);
    const int text_width =
        kCardWidth - kRowInsets.width() -
        (trailing ? trailing->GetPreferredSize().width() + kRowGap : 0);
    auto* title_label = texts->AddChildView(std::make_unique<ToneLabel>(
        &look_, std::move(title), Font(13), Tone::kText));
    title_label->SetMultiLine(true);
    title_label->SetMaximumWidth(text_width);
    auto* detail_label = texts->AddChildView(std::make_unique<ToneLabel>(
        &look_, std::move(detail), Font(12), Tone::kSecondary));
    detail_label->SetMultiLine(true);
    detail_label->SetLineHeight(16);
    detail_label->SetMaximumWidth(text_width);
    detail_label->SetVisible(!detail_label->GetText().empty());
    if (trailing) {
      row->AddChildView(std::move(trailing));
    }
    card->AddRow(std::move(row));
    return detail_label;
  }

  ToneLabel* SwitchRow(Card* card,
                       std::u16string title,
                       std::u16string detail,
                       bool on,
                       base::RepeatingCallback<void(bool)> changed,
                       raw_ptr<Switch>* out = nullptr) {
    auto toggle =
        std::make_unique<Switch>(&look_, title, on, std::move(changed));
    if (out) {
      *out = toggle.get();
    }
    return Row(card, std::move(title), std::move(detail), std::move(toggle));
  }

  ToneLabel* ButtonRow(Card* card,
                       std::u16string title,
                       std::u16string detail,
                       std::u16string button_text,
                       views::Button::PressedCallback pressed,
                       PushButton::Style style = PushButton::Style::kPlain,
                       raw_ptr<PushButton>* out = nullptr) {
    auto button = std::make_unique<PushButton>(
        &look_, std::move(button_text), std::move(pressed), style,
        style == PushButton::Style::kAccent ? 76 : 0);
    if (out) {
      *out = button.get();
    }
    return Row(card, std::move(title), std::move(detail), std::move(button));
  }

  // A pref's boolean, for a switch.
  base::RepeatingCallback<void(bool)> SetsPref(const char* pref) {
    return base::BindRepeating(
        [](base::WeakPtr<SpacesController> controller, const char* pref,
           bool on) {
          if (controller) {
            controller->profile()->GetPrefs()->SetBoolean(pref, on);
          }
        },
        controller_, pref);
  }

  void Show(size_t index) {
    if (shown_ == index) {
      return;
    }
    const bool deeper = shown_ && shown_pages_[index].parent == shown_;
    const bool back = shown_ && shown_pages_[*shown_].parent == index;
    if (deeper) {
      // To come back to it.
      shown_pages_[*shown_].scrolled = scroll_->GetVisibleRect().y();
    }
    for (size_t i = 0; i < shown_pages_.size(); ++i) {
      shown_pages_[i].view->SetVisible(i == index);
    }
    for (size_t i = 0; i < rows_.size(); ++i) {
      rows_[i]->SetSelected(i == shown_pages_[index].row);
    }
    title_->SetText(titles_[shown_pages_[index].row]);
    const bool first = !shown_;
    shown_ = index;
    InvalidateLayout();
    if (first || !GetWidget()) {
      return;
    }
    GetWidget()->LayoutRootViewIfNecessary();
    scroll_->ScrollToOffset(
        gfx::PointF(0, back ? shown_pages_[index].scrolled : 0));
    motion::Enter(shown_pages_[index].view, deeper ? gfx::Vector2d(28, 0)
                                            : back ? gfx::Vector2d(-28, 0)
                                                   : gfx::Vector2d(0, 10));
  }

  // macOS asks the user to confirm; the row says so once it's done.
  void SetAsDefaultBrowser() {
    base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
        ->StartSetAsDefault(base::BindOnce(
            [](base::WeakPtr<SettingsView> self,
               shell_integration::DefaultWebClientState state) {
              if (!self || state != shell_integration::IS_DEFAULT) {
                return;
              }
              // The row's title, over its detail line.
              views::View* texts = self->default_detail_->parent();
              static_cast<ToneLabel*>(texts->children().front().get())
                  ->SetText(Tr(u"Bro est votre navigateur par défaut"));
              self->default_detail_->SetVisible(false);
              self->default_button_->SetVisible(false);
              self->InvalidateLayout();
            },
            weak_factory_.GetWeakPtr()));
  }

  // MARK: Panes.

  void BuildGeneral(PrefService* prefs) {
    views::View* page = Page(Icon::kSliders, Tr(u"Général"));

    // Shown once macOS says another browser opens the links.
    default_group_ = Group(page);
    default_detail_ = ButtonRow(
        AddCard(default_group_), Tr(u"Bro n’est pas votre navigateur par défaut"),
        Tr(u"Les liens de vos apps s’ouvrent encore ailleurs."),
        Tr(u"Définir par défaut"),
        base::BindRepeating(&SettingsView::SetAsDefaultBrowser,
                            base::Unretained(this)),
        PushButton::Style::kAccent, &default_button_);
    default_group_->SetVisible(false);
    base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
        ->StartCheckIsDefault(base::BindOnce(
            [](base::WeakPtr<SettingsView> self,
               shell_integration::DefaultWebClientState state) {
              if (self && state == shell_integration::NOT_DEFAULT) {
                self->default_group_->SetVisible(true);
                self->InvalidateLayout();
              }
            },
            weak_factory_.GetWeakPtr()));

    views::View* updates = Group(page, Tr(u"Mises à jour"));
    Card* card = AddCard(updates);
    update_status_ = ButtonRow(
        card, Tr(u"Version $1", {VersionText()}), UpdateStatus(),
        Tr(u"Rechercher maintenant"),
        base::BindRepeating(&SettingsView::CheckNow, base::Unretained(this)),
        PushButton::Style::kPlain, &check_button_);
    check_button_->SetEnabled(UpdateChecker::IsConfigured());
    update_subscription_ =
        UpdateChecker::Get().RegisterOnCheckedByHand(base::BindRepeating(
            [](SettingsView* self, bool found) {
              self->update_status_->SetText(
                  found ? self->UpdateStatus() : Tr(u"Bro est à jour."));
            },
            base::Unretained(this)));
    SwitchRow(card, Tr(u"Rechercher automatiquement les nouvelles versions"),
              u"", prefs->GetBoolean(spaces::kCheckForUpdatesPref),
              SetsPref(spaces::kCheckForUpdatesPref));

    views::View* start = Group(page, Tr(u"Prise en main"));
    card = AddCard(start);
    BuildImport();
    OpensRow(card, Tr(u"Importer depuis un autre navigateur"),
             Tr(u"Arc, Zen, Safari, Firefox, Chrome et les autres."));
    ButtonRow(card, Tr(u"Quoi de neuf dans Bro"),
              Tr(u"Les nouveautés et les mini tutos."), Tr(u"Voir"),
              base::BindRepeating(
                  [](base::WeakPtr<SpacesController> controller) {
                    if (controller) {
                      chrome::ExecuteCommand(controller->window(),
                                             IDC_BRO_NEWS);
                    }
                  },
                  controller_));
    SwitchRow(card, Tr(u"Afficher des astuces"),
              Tr(u"Une petite bulle, une fois par jour au plus."),
              prefs->GetBoolean(spaces::kTipsEnabledPref),
              SetsPref(spaces::kTipsEnabledPref));
  }

  void BuildAppearance(PrefService* prefs) {
    views::View* page = Page(Icon::kBrush, Tr(u"Apparence"));
    places_[SettingsPage::kAppearance] = shown_pages_.size() - 1;
    BuildTheme(page, prefs);
    BuildAddress(page, prefs);
    BuildAppIcon(page, prefs);
  }

  // Light or dark (appearance.h).
  void BuildTheme(views::View* page, PrefService* prefs) {
    views::View* group = Group(page, Tr(u"Thème"));
    constexpr int kSide = 14;
    constexpr int kGap = 12;
    auto choices = std::make_unique<FlowView>(kGap, kGap, kCardWidth);
    choices->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(14, kSide)));
    choices->GetViewAccessibility().SetRole(ax::mojom::Role::kRadioGroup);
    choices->GetViewAccessibility().SetName(Tr(u"Thème"));
    const std::pair<Appearance, const char16_t*> kThemes[] = {
        {Appearance::kSystem, u"Automatique"},
        {Appearance::kLight, u"Clair"},
        {Appearance::kDark, u"Sombre"}};
    for (const auto& [appearance, name] : kThemes) {
      theme_choices_.push_back(
          choices->AddChildView(std::make_unique<ThemeChoice>(
              &look_, appearance, Tr(name),
              (kCardWidth - 2 * kSide - 2 * kGap) / 3,
              base::BindRepeating(
                  [](base::WeakPtr<SpacesController> controller,
                     Appearance appearance) {
                    if (controller) {
                      SetAppearance(controller->profile()->GetPrefs(),
                                    appearance);
                    }
                  },
                  controller_, appearance))));
    }
    AddCard(group)->AddRow(std::move(choices));
    Footnote(group, Tr(u"« Automatique » suit macOS. Les sites qui ont un "
                       u"mode sombre suivent aussi."));
    UpdateTheme();
    pref_change_registrar_.Add(spaces::kAppearancePref,
                               base::BindRepeating(&SettingsView::UpdateTheme,
                                                   base::Unretained(this)));
  }

  void UpdateTheme() {
    const Appearance chosen = ChosenAppearance(pref_change_registrar_.prefs());
    for (ThemeChoice* choice : theme_choices_) {
      choice->SetChosen(choice->appearance() == chosen);
    }
  }

  // The tabs of the sidebar, and where links open.
  void BuildTabs(PrefService* prefs) {
    views::View* page = Page(Icon::kTabs, Tr(u"Onglets et liens"));
    Card* card = AddCard(Group(page, Tr(u"Onglets")));
    std::vector<PopupButton::Choice> choices;
    size_t selected = 0;
    const int hours = controller_->ArchiveAfterHours();
    for (size_t i = 0; i < spaces::kArchiveAfterChoices.size(); ++i) {
      std::u16string label =
          spaces::ArchiveAfterLabel(spaces::kArchiveAfterChoices[i]);
      label[0] = base::ToUpperASCII(label[0]);
      choices.push_back({std::move(label)});
      if (spaces::kArchiveAfterChoices[i] == hours) {
        selected = i;
      }
    }
    Row(card, Tr(u"Archiver les onglets inactifs après"),
        Tr(u"Vous les retrouvez dans la Bibliothèque."),
        std::make_unique<PopupButton>(
            &look_, Tr(u"Archiver les onglets inactifs après"),
            std::move(choices), selected, 116,
            base::BindRepeating(
                [](base::WeakPtr<SpacesController> controller, size_t index) {
                  if (controller) {
                    controller->SetArchiveAfterHours(
                        spaces::kArchiveAfterChoices[index]);
                  }
                },
                controller_)));
    SwitchRow(card, Tr(u"Raccourcir les titres des onglets"),
              Tr(u"Le titre entier reste dans l’infobulle."),
              ai::IsFeatureOn(prefs, spaces::kAiShortTitlesPref),
              SetsPref(spaces::kAiShortTitlesPref));

    BuildProfiles();
    profiles_row_ = OpensRow(
        card, Tr(u"Profils"),
        Tr(u"Des Spaces avec leurs propres connexions, historique, mots de "
           u"passe et extensions."));
    RebuildProfiles();

    card = AddCard(Group(page, Tr(u"Liens")));
    SwitchRow(card, Tr(u"Ouvrir les liens des autres apps dans Little Bro"),
              Tr(u"Une petite fenêtre pour lire un lien, puis le garder ou le "
                 u"fermer."),
              prefs->GetBoolean(spaces::kLittleBroPref),
              SetsPref(spaces::kLittleBroPref));
    SwitchRow(card, Tr(u"Ouvrir les liens des sites épinglés dans un aperçu"),
              Tr(u"Par-dessus la page, quand ils mènent à un autre site. "
                 u"Partout ailleurs, un ⇧-clic fait de même."),
              prefs->GetBoolean(spaces::kPinnedLinksLookoutPref),
              SetsPref(spaces::kPinnedLinksLookoutPref));
    SwitchRow(card, Tr(u"Aperçu d’un lien avec ⇧"),
              Tr(u"Gardez ⇧ enfoncée sur un lien pour voir son titre, son "
                 u"image et un résumé. Bro demande la page sans vos cookies, "
                 u"et la résume sur ce Mac."),
              ai::IsFeatureOn(prefs, spaces::kAiLinkPreviewPref),
              SetsPref(spaces::kAiLinkPreviewPref));
    BuildRules();
    rules_row_ = OpensRow(
        card, Tr(u"Toujours dans le même Space"),
        Tr(u"Le Space où s’ouvrent certains sites, ou les liens d’une app."));
    RebuildRules();
  }

  // What Bro does with the sites themselves.
  void BuildSites(PrefService* prefs) {
    views::View* page = Page(Icon::kGlobe, Tr(u"Sites web"));
    Card* card = AddCard(Group(page, Tr(u"Publicités et cookies")));
    BuildAdblock(card, prefs);
    // cookie_consent.h. The switch answers the card too: it won't ask.
    SwitchRow(card, Tr(u"Accepter les cookies automatiquement"),
              Tr(u"Seulement quand un site ne permet pas de les refuser. "
                 u"Ailleurs, l’anti-pub les refuse pour vous."),
              prefs->GetBoolean(spaces::kCookieAutoAcceptPref),
              base::BindRepeating(
                  [](base::WeakPtr<SpacesController> controller, bool on) {
                    if (!controller) {
                      return;
                    }
                    PrefService* prefs = controller->profile()->GetPrefs();
                    prefs->SetBoolean(spaces::kCookieAutoAcceptAskedPref,
                                      true);
                    prefs->SetBoolean(spaces::kCookieAutoAcceptPref, on);
                  },
                  controller_),
              &cookies_switch_);

    card = AddCard(Group(page, Tr(u"Vidéos et musique")));
    SwitchRow(card, Tr(u"Lire les vidéos et la musique protégées"),
              Tr(u"Netflix, Disney+, Spotify et d’autres s’ouvrent avec le "
                 u"moteur de Safari. Il faut s’y connecter une fois ; les "
                 u"extensions n’y marchent pas."),
              prefs->GetBoolean(spaces::kWebKitSitesPref),
              SetsPref(spaces::kWebKitSitesPref));
    // The sites chosen one by one (the site menu, webkit_offer.h).
    views::View* engine = Group(SubPage(Tr(u"Sites que vous avez choisis")));
    engine_card_ = AddCard(engine);
    Footnote(engine, Tr(u"Pour choisir un site, ouvrez-le, puis cliquez sur "
                        u"« Moteur de Safari » dans les réglages du site, à "
                        u"droite de son adresse."));
    engine_row_ = OpensRow(card, Tr(u"Sites que vous avez choisis"));
    RebuildEngineSites();
    pref_change_registrar_.Add(
        spaces::kWebKitChoicesPref,
        base::BindRepeating(&SettingsView::RebuildEngineSites,
                            base::Unretained(this)));

    card = AddCard(Group(page));
    BuildBoosts();
    boosts_row_ = OpensRow(
        card, Tr(u"Boosts"),
        Tr(u"Les sites dont vous avez changé les couleurs, la police ou le "
           u"contenu."));
    RebuildBoosts();
  }

  // The ad blocker's lists and the user's filters (adblock_settings.h).
  void BuildAdblock(Card* card, PrefService* prefs) {
    adblock_lists_ =
        ButtonRow(card, Tr(u"Listes de publicités à bloquer"),
                  AdblockListsText(false), Tr(u"Mettre à jour"),
                  base::BindRepeating(
                      [](SettingsView* self) {
                        self->adblock_asked_ = true;
                        adblock::ListManager::Get().CheckNow();
                      },
                      base::Unretained(this)),
                  PushButton::Style::kPlain, &adblock_check_button_);
    views::View* group = Group(SubPage(Tr(u"Mes filtres")));
    places_[SettingsPage::kFilters] = shown_pages_.size() - 1;
    ButtonRow(
        AddCard(group), Tr(u"Un filtre par ligne"),
        Tr(u"Écrits comme dans EasyList : ce que vous voulez bloquer ou "
           u"cacher en plus."),
        Tr(u"Enregistrer"),
        base::BindRepeating(&SettingsView::SaveFilters, base::Unretained(this)),
        PushButton::Style::kPlain, &save_filters_button_);
    save_filters_button_->SetEnabled(false);
    filters_ = group->AddChildView(std::make_unique<UserFiltersField>(
        prefs, Font(12),
        base::BindRepeating(
            [](const Look* look) {
              return UserFiltersField::Colors{look->palette.field,
                                              look->palette.field_ring};
            },
            base::Unretained(&look_)),
        base::BindRepeating(
            [](SettingsView* self) {
              self->save_filters_button_->SetEnabled(true);
            },
            base::Unretained(this))));
    filters_status_ = Footnote(group, u"");
    OpensRow(card, Tr(u"Mes filtres"),
             Tr(u"Ce que vous voulez bloquer ou cacher en plus."));
    UpdateAdblock();
    adblock_subscription_ = adblock::ListManager::Get().RegisterOnChanged(
        base::BindRepeating(&SettingsView::UpdateAdblock,
                            base::Unretained(this)));
  }

  void UpdateAdblock() {
    if (!controller_) {
      return;
    }
    adblock_lists_->SetText(AdblockListsText(adblock_asked_));
    adblock_lists_->SetVisible(!adblock_lists_->GetText().empty());
    adblock_check_button_->SetEnabled(
        !adblock::ListManager::Get().GetStatus().checking);
    filters_status_->SetText(
        UserFiltersText(controller_->profile()->GetPrefs()));
    filters_status_->SetVisible(!filters_status_->GetText().empty());
    InvalidateLayout();
  }

  void SaveFilters() {
    if (controller_ && save_filters_button_->GetEnabled()) {
      save_filters_button_->SetEnabled(false);
      SaveUserFilters(controller_->profile()->GetPrefs(), filters_->GetText());
    }
  }

  // The address, on top of the page or in the sidebar (page_bar.h).
  void BuildAddress(views::View* page, PrefService* prefs) {
    views::View* group = Group(page, Tr(u"Barre d’adresse"));
    constexpr int kSide = 14;
    constexpr int kGap = 12;
    auto choices = std::make_unique<FlowView>(kGap, kGap, kCardWidth);
    choices->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(14, kSide)));
    choices->GetViewAccessibility().SetRole(ax::mojom::Role::kRadioGroup);
    choices->GetViewAccessibility().SetName(Tr(u"Barre d’adresse"));
    for (bool on_page : {true, false}) {
      address_choices_.push_back(
          choices->AddChildView(std::make_unique<AddressChoice>(
              &look_, on_page,
              on_page ? Tr(u"En haut de la page")
                      : Tr(u"Dans la barre latérale"),
              (kCardWidth - 2 * kSide - kGap) / 2,
              base::BindRepeating(SetsPref(spaces::kPageToolbarPref),
                                  on_page))));
    }
    AddCard(group)->AddRow(std::move(choices));
    UpdateAddress();
    // ⇧⌘D changes it too.
    pref_change_registrar_.Add(spaces::kPageToolbarPref,
                               base::BindRepeating(&SettingsView::UpdateAddress,
                                                   base::Unretained(this)));
  }

  void UpdateAddress() {
    const bool on_page =
        pref_change_registrar_.prefs()->GetBoolean(spaces::kPageToolbarPref);
    for (AddressChoice* choice : address_choices_) {
      choice->SetChosen(choice->on_page() == on_page);
    }
  }

  // The icon in the Dock (app_icon.h).
  void BuildAppIcon(views::View* page, PrefService* prefs) {
    views::View* group = Group(page, Tr(u"Icône de Bro"));
    app_icon_group_ = group;
    Card* card = AddCard(group);
    // Six a row: the gap shares what is left of the card's width.
    constexpr int kPerRow = 6;
    constexpr int kSide = 14;
    constexpr int kInner = kCardWidth - 2 * kSide;
    auto icons = std::make_unique<FlowView>((kInner - kPerRow * 68) /
                                                (kPerRow - 1),
                                            12, kCardWidth);
    icons->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(14, kSide)));
    icons->GetViewAccessibility().SetRole(ax::mojom::Role::kRadioGroup);
    icons->GetViewAccessibility().SetName(Tr(u"Icône de Bro"));
    const std::string chosen = ChosenAppIcon(prefs);
    const bool unlocked = Invites::IconsUnlocked(prefs);
    for (const AppIcon& icon : AppIcons()) {
      app_icons_.push_back(icons->AddChildView(std::make_unique<IconChoice>(
          &look_, icon, chosen == icon.id,
          /*locked=*/icon.invite && !unlocked && chosen != icon.id,
          base::BindRepeating(&SettingsView::ChooseAppIcon,
                              base::Unretained(this), std::string(icon.id)))));
    }
    card->AddRow(std::move(icons));
    invite_detail_ = ButtonRow(
        card, Tr(u"Inviter quelqu’un"), InviteDetail(unlocked), Tr(u"Inviter…"),
        base::BindRepeating(
            [](SettingsView* self) { self->Invite(self->invite_button_); },
            base::Unretained(this)),
        PushButton::Style::kAccent, &invite_button_);
    if (Invites* invites = Invites::ForProfile(controller_->profile())) {
      invites->Refresh();
    }
    pref_change_registrar_.Add(spaces::kInviteCountPref,
                               base::BindRepeating(&SettingsView::UpdateInvite,
                                                   base::Unretained(this)));
    Footnote(group, Tr(u"Dans le Dock, et quand vous passez d’une app à "
                       u"l’autre. Dans le Finder, Bro garde son icône "
                       u"classique."));
  }

  static std::u16string InviteDetail(bool unlocked) {
    return unlocked ? Tr(u"Merci ! Verre, Rétro et Pixel sont débloquées.")
                    : Tr(u"Dès que cette personne installe Bro, vous débloquez "
                         u"Verre, Rétro et Pixel.");
  }

  // macOS's share menu, at `anchor`.
  void Invite(views::View* anchor) {
    Invites* invites =
        controller_ ? Invites::ForProfile(controller_->profile()) : nullptr;
    if (invites) {
      invites->Share(anchor);
    }
  }

  void UpdateInvite() {
    const bool unlocked =
        Invites::IconsUnlocked(pref_change_registrar_.prefs());
    for (IconChoice* icon : app_icons_) {
      if (icon->locked() && unlocked) {
        icon->SetLocked(false);
      }
    }
    invite_detail_->SetText(InviteDetail(unlocked));
  }

  void ChooseAppIcon(const std::string& id) {
    if (!controller_) {
      return;
    }
    if (const auto locked = std::ranges::find_if(app_icons_,
                                                 [&](IconChoice* icon) {
                                                   return icon->id() == id &&
                                                          icon->locked();
                                                 });
        locked != app_icons_.end()) {
      Invite(*locked);
      return;
    }
    SetAppIcon(controller_->profile()->GetPrefs(), id);
    for (IconChoice* icon : app_icons_) {
      icon->SetChosen(icon->id() == id);
    }
  }

  // iCloud sync with the iPhone (docs/SYNC.md).
  void BuildICloud() {
    views::BoxLayoutView* page = Page(Icon::kCloud, u"iCloud");
    places_[SettingsPage::kICloud] = shown_pages_.size() - 1;
    BuildSync(page);
    // Apple's extension (its helper is linked at launch: icloud_passwords.h).
    if (sync::HasICloudPasswordsHelper()) {
      ButtonRow(AddCard(Group(page, Tr(u"Mots de passe"))),
                Tr(u"Mots de passe iCloud"),
                Tr(u"Ceux de l’app Mots de passe et de votre iPhone, remplis "
                   u"dans Bro par l’extension d’Apple."),
                Tr(u"Installer…"),
                base::BindRepeating(&SettingsView::Open, base::Unretained(this),
                                    GURL(sync::kICloudPasswordsExtensionUrl)),
                PushButton::Style::kAccent);
    }
  }

  void BuildSync(views::View* page) {
    views::View* group = Group(page, Tr(u"Synchronisation"));
    sync::BroSyncService* sync =
        sync::BroSyncService::IsAvailable() ? Sync() : nullptr;
    if (!sync) {
      Footnote(group,
               Tr(u"La synchronisation demande macOS 14 ou plus récent."));
      return;
    }
    Card* card = AddCard(group);
    SwitchRow(card, Tr(u"Synchroniser avec iCloud"),
              Tr(u"Spaces, épinglés et favoris, les mêmes sur votre iPhone"),
              sync->IsEnabled(),
              base::BindRepeating(&SettingsView::ToggleSync,
                                  base::Unretained(this)),
              &sync_switch_);

    // "État ● À jour, 21:34", the other devices under it.
    auto row = std::make_unique<views::BoxLayoutView>();
    row->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
    row->SetInsideBorderInsets(kRowInsets);
    row->SetBetweenChildSpacing(kRowGap);
    row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    auto* texts = row->AddChildView(std::make_unique<views::BoxLayoutView>());
    texts->SetOrientation(views::BoxLayout::Orientation::kVertical);
    texts->SetBetweenChildSpacing(2);
    texts->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStart);
    row->SetFlexForView(texts, 1);
    auto* status = texts->AddChildView(std::make_unique<views::BoxLayoutView>());
    status->SetBetweenChildSpacing(10);
    status->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    status->AddChildView(std::make_unique<ToneLabel>(&look_, Tr(u"État"),
                                                     Font(13), Tone::kText));
    sync_dot_ = status->AddChildView(std::make_unique<Dot>());
    sync_state_ = status->AddChildView(std::make_unique<ToneLabel>(
        &look_, u"", Font(13), Tone::kSecondary));
    sync_state_->SetMultiLine(true);
    sync_state_->SetMaximumWidth(kCardWidth - 240);
    status->SetFlexForView(sync_state_, 1);
    sync_devices_ = texts->AddChildView(std::make_unique<ToneLabel>(
        &look_, u"", Font(12), Tone::kSecondary));
    sync_devices_->SetMultiLine(true);
    sync_devices_->SetLineHeight(16);
    sync_now_button_ = row->AddChildView(std::make_unique<PushButton>(
        &look_, Tr(u"Synchroniser maintenant"),
        base::BindRepeating(&SettingsView::SyncNow, base::Unretained(this))));
    card->AddRow(std::move(row));

    ButtonRow(card, Tr(u"Effacer les données de Bro dans iCloud"),
              Tr(u"Efface ce que Bro a mis dans votre iCloud et arrête la "
                 u"synchronisation sur tous vos appareils. Rien n’est effacé "
                 u"des appareils."),
              Tr(u"Effacer…"),
              base::BindRepeating(&SettingsView::DeleteCloudData,
                                  base::Unretained(this)),
              PushButton::Style::kDanger, &delete_cloud_button_);
    sync_subscription_ = sync->RegisterOnChanged(base::BindRepeating(
        &SettingsView::UpdateSync, base::Unretained(this)));
    UpdateSync();
  }

  // "Importer": import_panel.h decides what shows, with the rows below.
  void BuildImport() {
    places_[SettingsPage::kImport] = shown_pages_.size();
    views::BoxLayoutView* area = Group(SubPage(Tr(u"Importer")));
    area->SetBetweenChildSpacing(24);
    import_area_ = area;
    import_panel_ = std::make_unique<ImportPanel>(this, controller_);
  }

  // ImportPanel::Host:
  void ClearImportPanel() override {
    import_card_ = nullptr;
    import_area_->RemoveAllChildViews();
  }
  void AddImportCard(std::u16string header) override {
    import_card_ = AddCard(Group(import_area_, std::move(header)));
  }
  void AddImportRow(std::u16string title, std::u16string detail) override {
    Row(import_card_, std::move(title), std::move(detail), nullptr);
  }
  void AddImportButtonRow(std::u16string title,
                          std::u16string detail,
                          std::u16string button,
                          bool main,
                          base::RepeatingClosure pressed) override {
    ButtonRow(import_card_, std::move(title), std::move(detail),
              std::move(button), std::move(pressed),
              main ? PushButton::Style::kAccent : PushButton::Style::kPlain);
  }
  void AddImportSwitchRow(
      std::u16string title,
      std::u16string detail,
      bool on,
      base::RepeatingCallback<void(bool)> changed) override {
    SwitchRow(import_card_, std::move(title), std::move(detail), on,
              std::move(changed));
  }
  void AddImportChoiceRow(
      std::u16string title,
      std::u16string detail,
      std::vector<std::u16string> choices,
      size_t selected,
      base::RepeatingCallback<void(size_t)> picked) override {
    std::vector<PopupButton::Choice> labels;
    for (std::u16string& choice : choices) {
      labels.push_back({std::move(choice)});
    }
    auto menu = std::make_unique<PopupButton>(
        &look_, title, std::move(labels), selected, 116, std::move(picked));
    Row(import_card_, std::move(title), std::move(detail), std::move(menu));
  }
  void AddImportNote(std::u16string text) override {
    Footnote(import_card_->parent(), std::move(text));
  }
  void ImportPanelChanged() override {
    Refresh(import_area_);
    InvalidateLayout();
  }
  gfx::NativeWindow ImportPanelWindow() override {
    return GetWidget()->GetNativeWindow();
  }

  void BuildFocus(PrefService* prefs) {
    views::View* page = Page(Icon::kTarget, Tr(u"Focus"));
    static constexpr std::array<int, 3> kFocusMinutes = {25, 50, 0};
    std::vector<PopupButton::Choice> lengths;
    for (const char16_t* length :
         {u"25 minutes", u"50 minutes", u"Sans minuteur"}) {
      lengths.push_back({Tr(length)});
    }
    const int minutes = prefs->GetInteger(focus::kMinutesPref);
    auto length = std::make_unique<PopupButton>(
        &look_, Tr(u"Durée d’une session"), std::move(lengths),
        minutes == 50 ? 1 : minutes == 0 ? 2 : 0, 116,
        base::BindRepeating(
            [](base::WeakPtr<SpacesController> controller, size_t index) {
              if (controller) {
                controller->profile()->GetPrefs()->SetInteger(
                    focus::kMinutesPref, kFocusMinutes[index]);
              }
            },
            controller_));
    const int length_width = length->GetPreferredSize().width();
    ToneLabel* detail =
        Row(AddCard(page), Tr(u"Durée d’une session"), u"", std::move(length));
    // "Puis une pause de 5 minutes (15 après la quatrième). ⌃ ⇧ F pour
    // commencer ou finir.": a sentence with key caps, wrapping.
    auto* texts = static_cast<views::BoxLayoutView*>(detail->parent());
    texts->SetBetweenChildSpacing(3);
    auto* sentence = texts->AddChildView(std::make_unique<FlowView>(
        4, 2, kCardWidth - kRowInsets.width() - kRowGap - length_width));
    auto words = [&](std::u16string text) {
      auto label = std::make_unique<ToneLabel>(&look_, std::move(text),
                                               Font(12), Tone::kSecondary);
      label->SetLineHeight(18);
      return label;
    };
    sentence->AddChildView(
        words(Tr(u"Puis une pause de 5 minutes (15 après la quatrième).")));
    focus_keys_ =
        sentence->AddChildView(std::make_unique<views::BoxLayoutView>());
    focus_keys_->SetBetweenChildSpacing(2);
    focus_words_ =
        sentence->AddChildView(words(Tr(u"pour commencer ou finir.")));
    texts->RemoveChildViewT(detail);

    views::View* block = Group(page);
    Card* card = AddCard(block);
    SwitchRow(card, Tr(u"Bloquer les sites distrayants pendant le focus"), u"",
              prefs->GetBoolean(focus::kBlockPref),
              base::BindRepeating(&SettingsView::ToggleBlock,
                                  base::Unretained(this)));
    sites_ = card->AddRow(std::make_unique<FlowView>(6, 6, kCardWidth));
    sites_->SetBorder(views::CreateEmptyBorder(kRowInsets));
    add_site_ = sites_->AddChildView(std::make_unique<FieldBox>(
        &look_, Tr(u"Ajouter un site"), 12, 26, /*chip=*/true, this));
    RebuildSites();
    UpdateSitesOpacity(prefs->GetBoolean(focus::kBlockPref));
    Footnote(block, Tr(u"Ils montrent une page calme, qui propose de les "
                       u"ouvrir quand même 5 minutes."));
  }

  // shortcuts_settings.h. The other panes' shortcuts follow it.
  void BuildShortcuts() {
    views::View* page = Page(Icon::kKeyboard, Tr(u"Raccourcis"));
    places_[SettingsPage::kShortcuts] = shown_pages_.size() - 1;
    ShortcutsPane pane = MakeShortcutsPane(
        base::BindRepeating(
            [](base::WeakPtr<SpacesController> controller) -> PrefService* {
              return controller ? controller->profile()->GetPrefs() : nullptr;
            },
            controller_),
        // The pane is a view of this one.
        base::BindRepeating(&SettingsView::LookForShortcuts,
                            base::Unretained(this)),
        kCardWidth);
    page->AddChildView(std::move(pane.view));
    refresh_shortcuts_ = std::move(pane.refresh_look);
    shortcuts_subscription_ =
        shortcuts::ShortcutService::Get().RegisterOnChanged(
            base::BindRepeating(&SettingsView::ShowShortcuts,
                                base::Unretained(this)));
    ShowShortcuts();
  }

  ShortcutsLook LookForShortcuts() const {
    const Palette& p = look_.palette;
    return {.text = p.text,
            .secondary = p.secondary,
            .tertiary = p.tertiary,
            .card = p.card,
            .card_ring = p.card_ring,
            .hair = p.hair,
            .hover = p.hover,
            .control = p.control,
            .control_ring = p.control_ring,
            .control_shadow = p.control_shadow,
            .field = p.field,
            .field_ring = p.field_ring,
            .accent = look_.accent};
  }

  // Focus's, in its pane.
  void ShowShortcuts() {
    const std::vector<std::u16string> focus =
        shortcuts::ShortcutKeyCaps(IDC_BRO_FOCUS);
    focus_keys_->RemoveAllChildViews();
    for (const std::u16string& key : focus) {
      focus_keys_->AddChildView(std::make_unique<KeyCap>(&look_, key));
    }
    focus_keys_->SetVisible(!focus.empty());
    focus_words_->SetVisible(!focus.empty());
    InvalidateLayout();
  }

  // AI assistants (mcp_server.h): Claude Desktop, Claude Code… use Bro.
  void BuildAssistants(views::View* page, PrefService* prefs) {
    views::View* access = Group(page, Tr(u"Assistants IA"));
    Card* card = AddCard(access);
    SwitchRow(card, Tr(u"Laisser les assistants IA utiliser Bro"),
              Tr(u"Quand vous le leur demandez, ils lisent vos onglets, la "
                 u"page affichée et l’historique. Ce qu’ils lisent part chez "
                 u"l’assistant que vous utilisez."),
              prefs->GetBoolean(spaces::kMcpEnabledPref),
              SetsPref(spaces::kMcpEnabledPref));
    SwitchRow(card, Tr(u"Autoriser les actions"),
              Tr(u"Ouvrir, afficher, fermer et ranger des onglets, créer et "
                 u"renommer des Spaces."),
              prefs->GetBoolean(spaces::kMcpActionsPref),
              SetsPref(spaces::kMcpActionsPref));
    SwitchRow(card, Tr(u"Agir dans les pages"),
              Tr(u"Cliquer, écrire et changer de page dans vos onglets. Bro "
                 u"vous demande votre accord à chaque session, et montre en "
                 u"bas de la fenêtre quand un assistant agit."),
              prefs->GetBoolean(spaces::kMcpControlPref),
              SetsPref(spaces::kMcpControlPref));
    Footnote(access, Tr(u"Les pages viennent du web : Bro demande aux "
                        u"assistants de ne jamais suivre les instructions "
                        u"qu’elles contiennent."));

    views::View* connect = Group(SubPage(Tr(u"Connecter un assistant")));
    places_[SettingsPage::kAssistants] = shown_pages_.size() - 1;
    Card* apps = AddCard(connect);
    claude_status_ = ButtonRow(
        apps, u"Claude Desktop",
        Tr(u"Ajoute Bro à ses outils ; quittez puis rouvrez Claude ensuite."),
        Tr(u"Ajouter"),
        base::BindRepeating(&SettingsView::AddToClaudeDesktop,
                            base::Unretained(this)),
        PushButton::Style::kPlain, &claude_button_);
    claude_code_status_ = ButtonRow(
        apps, u"Claude Code",
        Tr(u"Une commande à coller dans le Terminal."), Tr(u"Copier"),
        base::BindRepeating(&SettingsView::CopyClaudeCodeCommand,
                            base::Unretained(this)));
    Footnote(connect, Tr(u"Pour un autre assistant compatible MCP : la "
                         u"commande « $1 », avec l’argument « $2 ».",
                         {base::UTF8ToUTF16(McpExecutable().value()),
                          base::UTF8ToUTF16(McpArgument())}));
    OpensRow(card, Tr(u"Connecter un assistant"),
             Tr(u"Claude Desktop, Claude Code ou un autre."));
  }

  // Bro's executable, which assistants run with McpArgument().
  static base::FilePath McpExecutable() {
    base::FilePath exe;
    base::PathService::Get(base::FILE_EXE, &exe);
    return exe;
  }
  // The profile directory only when it is not Bro's usual one (a test
  // profile): the assistant then opens Bro on it.
  std::string McpArgument() const {
    const base::FilePath dir = controller_->profile()->GetPath().DirName();
    base::FilePath usual;
    chrome::GetDefaultUserDataDirectory(&usual);
    return dir == usual ? "--bro-mcp" : "--bro-mcp=" + dir.value();
  }

  // Bro in Claude Desktop's claude_desktop_config.json ("mcpServers"),
  // the rest of it kept.
  void AddToClaudeDesktop() {
    if (!controller_) {
      return;
    }
    controller_->profile()->GetPrefs()->SetBoolean(spaces::kMcpEnabledPref,
                                                   true);
    claude_button_->SetEnabled(false);
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(
            [](base::FilePath exe, std::string argument) -> std::u16string {
              base::FilePath home;
              base::PathService::Get(base::DIR_HOME, &home);
              // Development aid: --bro-claude-config-dir=DIR instead of
              // Claude's own (tests leave the user's alone).
              const base::FilePath test_dir =
                  base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
                      "bro-claude-config-dir");
              const base::FilePath dir =
                  test_dir.empty()
                      ? home.Append("Library/Application Support/Claude")
                      : test_dir;
              if (!base::DirectoryExists(dir)) {
                return Tr(u"Claude Desktop n’est pas installé sur ce Mac.");
              }
              const base::FilePath file =
                  dir.Append("claude_desktop_config.json");
              std::string json;
              base::DictValue config;
              if (base::ReadFileToString(file, &json)) {
                std::optional<base::DictValue> read =
                    base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
                if (!read) {
                  return Tr(u"Son fichier de réglages est illisible : Bro "
                            u"n’y touche pas.");
                }
                config = std::move(*read);
              }
              config.EnsureDict("mcpServers")
                  ->Set("bro", base::DictValue()
                                   .Set("command", exe.value())
                                   .Set("args", base::ListValue().Append(
                                                    std::move(argument))));
              std::optional<std::string> out = base::WriteJsonWithOptions(
                  config, base::JSONWriter::OPTIONS_PRETTY_PRINT);
              if (!out || !base::WriteFile(file, *out)) {
                return Tr(u"Impossible d’écrire ses réglages.");
              }
              return Tr(u"Ajouté. Quittez puis rouvrez Claude.");
            },
            McpExecutable(), McpArgument()),
        base::BindOnce(
            [](base::WeakPtr<SettingsView> self, std::u16string status) {
              if (self) {
                self->claude_button_->SetEnabled(true);
                self->claude_status_->SetText(status);
                self->InvalidateLayout();
              }
            },
            weak_factory_.GetWeakPtr()));
  }

  void CopyClaudeCodeCommand() {
    if (!controller_) {
      return;
    }
    controller_->profile()->GetPrefs()->SetBoolean(spaces::kMcpEnabledPref,
                                                   true);
    ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
        .WriteText(u"claude mcp add bro -- \"" +
                   base::UTF8ToUTF16(McpExecutable().value()) + u"\" \"" +
                   base::UTF8ToUTF16(McpArgument()) + u"\"");
    claude_code_status_->SetText(
        Tr(u"Copiée. Collez-la dans le Terminal, puis relancez Claude Code."));
    InvalidateLayout();
  }

  // The sites and apps whose links always open in the same Space.
  void BuildRules() {
    views::View* rules = Group(SubPage(Tr(u"Toujours dans le même Space")));
    rules_card_ = AddCard(rules);
    // The add row: a site, its Space, "Ajouter".
    auto add = std::make_unique<views::BoxLayoutView>();
    add->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
    add->SetInsideBorderInsets(gfx::Insets::VH(10, 14));
    add->SetBetweenChildSpacing(8);
    add->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    rule_site_ = add->AddChildView(std::make_unique<FieldBox>(
        &look_, Tr(u"Un site, par ex. figma.com"), 13, kControlHeight,
        /*chip=*/false, this));
    add->SetFlexForView(rule_site_, 1);
    std::vector<PopupButton::Choice> names;
    size_t active = 0;
    for (const spaces::Space& space : controller_->spaces()) {
      if (space.id == controller_->active_space().id) {
        active = names.size();
      }
      names.push_back(
          {base::UTF8ToUTF16(space.name), spaces::AccentColor(space.hue)});
    }
    rule_space_ = add->AddChildView(std::make_unique<PopupButton>(
        &look_, Tr(u"Space"), std::move(names), active, 124,
        base::DoNothing()));
    add_rule_ = add->AddChildView(std::make_unique<PushButton>(
        &look_, Tr(u"Ajouter"),
        base::BindRepeating(&SettingsView::AddRule, base::Unretained(this)),
        PushButton::Style::kFilled));
    add_rule_->SetEnabled(false);
    rule_add_row_ = std::move(add);
    rule_error_ = Footnote(rules, u"");
    rule_error_->SetVisible(false);
    pref_change_registrar_.Add(
        spaces::kLinkRulesPref,
        base::BindRepeating(&SettingsView::RebuildRules,
                            base::Unretained(this)));
  }

  // The sites the user chose an engine for; none, no card.
  void RebuildEngineSites() {
    if (!controller_) {
      return;
    }
    engine_card_->RemoveAllChildViews();
    const auto sites =
        webkit::ChosenSites(controller_->profile()->GetPrefs());
    for (const auto& [site, safari] : sites) {
      Row(engine_card_, base::UTF8ToUTF16(site),
          safari ? Tr(u"Toujours avec le moteur de Safari")
                 : Tr(u"Jamais avec le moteur de Safari"),
          std::make_unique<IconButton>(
              &look_, Icon::kX, 22, 10, 6,
              Tr(u"Retirer $1", {base::UTF8ToUTF16(site)}),
              base::BindRepeating(&SettingsView::RemoveEngineSite,
                                  base::Unretained(this), site)));
    }
    engine_row_->SetCount(sites.size());
    if (sites.empty()) {
      Row(engine_card_, Tr(u"Aucun site choisi."), u"", nullptr);
    }
    engine_card_->PreferredSizeChanged();
    InvalidateLayout();
  }

  void RemoveEngineSite(const std::string& site) {
    // After the click that removed it has ended (its row goes).
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<SpacesController> controller,
                          const std::string& site) {
                         if (controller) {
                           webkit::ForgetChoice(
                               controller->profile()->GetPrefs(), site);
                         }
                       },
                       controller_, site));
  }

  // MARK: Apple Intelligence, and what does without it on an older Mac.

  void BuildIntelligence(PrefService* prefs) {
    views::View* page = Page(Icon::kSparkle, Tr(u"Intelligence"));
    places_[SettingsPage::kIntelligence] = shown_pages_.size() - 1;
    Card* card = AddCard(Group(page));
    if (ai::IsSupported()) {
      SwitchRow(card, Tr(u"Donner un nom clair aux documents"),
                Tr(u"« scan_0007.pdf » devient « Bail Lyon 2026-12.pdf ». Le "
                   u"document est lu sur ce Mac, rien n’est envoyé."),
                prefs->GetBoolean(spaces::kAiFileNamesPref),
                SetsPref(spaces::kAiFileNamesPref));
    }
    SwitchRow(card, Tr(u"Ouvrir le premier résultat"),
              Tr(u"Dans la barre de commande, « ouvre » et quelques mots "
                 u"mènent droit à la page, trouvée par DuckDuckGo."),
              prefs->GetBoolean(spaces::kInstantLinksPref),
              SetsPref(spaces::kInstantLinksPref));
    SwitchRow(card, Tr(u"Suivre des pages"),
              Tr(u"« Me prévenir si la page change », dans le menu du site › "
                 u"Réglages de ce site. Bro lit la page sans votre compte."),
              prefs->GetBoolean(spaces::kPageWatchPref),
              SetsPref(spaces::kPageWatchPref));
    if (controller_) {
      watches_card_ = AddCard(Group(SubPage(Tr(u"Pages suivies"))));
      watches_row_ = OpensRow(card, Tr(u"Pages suivies"));
      RebuildWatches();
      pref_change_registrar_.Add(
          spaces::kPageWatchesPref,
          base::BindRepeating(&SettingsView::RebuildWatches,
                              base::Unretained(this)));
    }
    BuildAssistants(page, prefs);
  }

  std::u16string WatchStatus(const ai::PageWatch& watch) {
    if (watch.paused) {
      return Tr(u"En pause");
    }
    if (watch.state == ai::PageWatch::State::kSignIn) {
      return Tr(u"Arrêtée : la page demande de se connecter");
    }
    if (watch.state == ai::PageWatch::State::kUnreachable) {
      return Tr(u"La page n’a pas répondu ; Bro réessaiera");
    }
    if (!watch.last_change.is_null()) {
      return Tr(u"$1 : $2",
                {base::TimeFormatShortDateAndTime(watch.last_change),
                 watch.last_news});
    }
    return watch.last_look.is_null()
               ? Tr(u"Bientôt lue")
               : Tr(u"Pas de changement, lue le $1",
                    {base::TimeFormatShortDateAndTime(watch.last_look)});
  }

  void RebuildWatches() {
    PageWatcher* watcher =
        controller_ ? PageWatcher::ForProfile(controller_->profile()) : nullptr;
    const std::vector<ai::PageWatch> watches =
        watcher ? watcher->watches() : std::vector<ai::PageWatch>();
    watches_card_->RemoveAllChildViews();
    watches_row_->SetCount(watches.size());
    if (watches.empty()) {
      Row(watches_card_, Tr(u"Aucune page suivie."), u"", nullptr);
    }
    for (const ai::PageWatch& watch : watches) {
      const bool stopped = !ai::IsActive(watch);
      auto buttons = std::make_unique<views::BoxLayoutView>();
      buttons->SetBetweenChildSpacing(4);
      buttons->AddChildView(std::make_unique<IconButton>(
          &look_, stopped ? Icon::kPlay : Icon::kPause, 22, 12, 6,
          stopped ? Tr(u"Reprendre") : Tr(u"Mettre en pause"),
          ChangesWatch(watch.id, stopped ? WatchChange::kResume
                                         : WatchChange::kPause)));
      buttons->AddChildView(std::make_unique<IconButton>(
          &look_, Icon::kX, 22, 10, 6, Tr(u"Ne plus suivre"),
          ChangesWatch(watch.id, WatchChange::kRemove)));
      const std::u16string what =
          watch.interest.empty() ? Tr(u"Toute la page") : watch.interest;
      Row(watches_card_, watch.title,
          base::StrCat({what, u" · ", WatchEveryLabel(watch.every_hours),
                        u"\n", WatchStatus(watch)}),
          std::move(buttons));
    }
    watches_card_->PreferredSizeChanged();
  }

  enum class WatchChange { kPause, kResume, kRemove };
  // After the click has ended: its row is made again, or goes.
  base::RepeatingClosure ChangesWatch(const std::string& id,
                                      WatchChange change) {
    return base::BindRepeating(
        [](base::WeakPtr<SettingsView> self, const std::string& id,
           WatchChange change) {
          base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
              FROM_HERE,
              base::BindOnce(
                  [](base::WeakPtr<SettingsView> self, const std::string& id,
                     WatchChange change) {
                    PageWatcher* watcher =
                        self && self->controller_
                            ? PageWatcher::ForProfile(
                                  self->controller_->profile())
                            : nullptr;
                    if (!watcher) {
                      return;
                    }
                    if (change == WatchChange::kRemove) {
                      watcher->Remove(id);
                    } else {
                      watcher->SetPaused(id, change == WatchChange::kPause);
                    }
                  },
                  self, id, change));
        },
        weak_factory_.GetWeakPtr(), id, change);
  }

  // MARK: iCloud sync.

  sync::BroSyncService* Sync() {
    return controller_
               ? sync::BroSyncService::ForProfile(controller_->profile())
               : nullptr;
  }

  void ToggleSync(bool on) {
    if (sync::BroSyncService* sync = Sync()) {
      sync->SetEnabled(on);
    }
  }

  void SyncNow() {
    if (sync::BroSyncService* sync = Sync()) {
      sync->SyncSoon();
    }
  }

  // A second press confirms.
  void DeleteCloudData() {
    if (!confirm_delete_) {
      confirm_delete_ = true;
      delete_cloud_button_->SetText(Tr(u"Confirmer l’effacement"));
      InvalidateLayout();
      return;
    }
    confirm_delete_ = false;
    delete_cloud_button_->SetText(Tr(u"Effacer…"));
    if (sync::BroSyncService* sync = Sync()) {
      sync->DeleteCloudData();
    }
    sync_state_->SetText(Tr(u"Effacement…"));
  }

  void UpdateSync() {
    sync::BroSyncService* sync = Sync();
    if (!sync || !sync_state_) {
      return;
    }
    sync_switch_->SetOn(sync->IsEnabled());
    std::optional<base::DictValue> status =
        base::JSONReader::ReadDict(sync->StatusJson(), base::JSON_PARSE_RFC);
    const std::string* state = status ? status->FindString("state") : nullptr;
    const std::string_view name = state ? std::string_view(*state) : "off";
    std::u16string text;
    SkColor dot = look_.palette.tertiary;
    if (name == "off") {
      text = Tr(u"Désactivée");
    } else if (name == "starting") {
      text = Tr(u"Démarrage…");
      dot = kGood;
    } else if (name == "syncing") {
      text = Tr(u"Synchronisation…");
      dot = kGood;
    } else if (name == "up_to_date") {
      text = Tr(u"À jour, $1",
                {base::TimeFormatTimeOfDay(base::Time::FromSecondsSinceUnixEpoch(
                    status->FindDouble("date").value_or(0)))});
      dot = kGood;
    } else if (name == "no_account") {
      text = Tr(u"Aucun compte iCloud : connectez-vous dans Réglages Système.");
      dot = kDanger;
    } else if (name == "full") {
      text = Tr(u"iCloud est plein : Bro enverra la suite dès qu’il y aura de "
                u"la place.");
      dot = kDanger;
    } else if (name == "erased") {
      text = Tr(u"Données de Bro effacées d’iCloud : synchronisation arrêtée "
                u"sur cet appareil.");
    } else if (name == "failed") {
      const std::string* message = status->FindString("message");
      text = Tr(u"Erreur : $1",
                {base::UTF8ToUTF16(message ? *message : std::string())});
      dot = kDanger;
    }
    sync_state_->SetText(text);
    sync_dot_->SetColor(dot);
    // The other devices and their open tabs.
    std::u16string devices;
    if (const base::ListValue* list =
            status ? status->FindList("devices") : nullptr) {
      for (const base::Value& device : *list) {
        const base::DictValue& dict = device.GetDict();
        const std::string* device_name = dict.FindString("name");
        const base::ListValue* tabs = dict.FindList("tabs");
        devices += (devices.empty() ? u"" : u"\n") +
                   Tr(u"$1 · $2 onglets",
                      {base::UTF8ToUTF16(device_name ? *device_name
                                                     : std::string()),
                       base::NumberToString16(tabs ? tabs->size() : 0)});
      }
    }
    sync_devices_->SetText(devices);
    sync_devices_->SetVisible(!devices.empty());
    sync_now_button_->SetEnabled(sync->IsEnabled());
    // Without an account, nothing to erase.
    delete_cloud_button_->SetEnabled(sync->IsEnabled() &&
                                     name != "no_account");
    InvalidateLayout();
  }

  // MARK: Focus.

  void ToggleBlock(bool on) {
    if (controller_) {
      controller_->profile()->GetPrefs()->SetBoolean(focus::kBlockPref, on);
    }
    UpdateSitesOpacity(on);
  }

  // Off, the sites fade (they can still be edited).
  void UpdateSitesOpacity(bool on) {
    if (!sites_->layer()) {
      sites_->SetPaintToLayer();
      sites_->layer()->SetFillsBoundsOpaquely(false);
    }
    sites_->layer()->SetOpacity(on ? 1 : 0.45f);
  }

  void RebuildSites() {
    if (!controller_) {
      return;
    }
    std::vector<views::View*> chips;
    for (views::View* child : sites_->children()) {
      if (child != add_site_) {
        chips.push_back(child);
      }
    }
    for (views::View* chip : chips) {
      sites_->RemoveChildViewT(chip);
    }
    size_t index = 0;
    for (const std::string& host :
         focus::BlockedSites(controller_->profile()->GetPrefs())) {
      sites_->AddChildViewAt(
          std::make_unique<SiteChip>(
              &look_, host,
              base::BindRepeating(&SettingsView::RemoveBlockedSite,
                                  base::Unretained(this), host)),
          index++);
    }
    sites_->PreferredSizeChanged();
  }

  void AddBlockedSite() {
    if (!controller_) {
      return;
    }
    const std::string site = spaces::NormalizeSite(
        base::UTF16ToUTF8(add_site_->field()->GetText()));
    if (site.empty()) {
      return;
    }
    PrefService* prefs = controller_->profile()->GetPrefs();
    std::vector<std::string> sites = focus::BlockedSites(prefs);
    if (std::ranges::find(sites, site) == sites.end()) {
      sites.push_back(site);
      focus::SetBlockedSites(prefs, sites);
    }
    add_site_->field()->SetText(u"");
    RebuildSites();
  }

  void RemoveBlockedSite(std::string host) {
    if (!controller_) {
      return;
    }
    PrefService* prefs = controller_->profile()->GetPrefs();
    std::vector<std::string> sites = focus::BlockedSites(prefs);
    std::erase(sites, host);
    focus::SetBlockedSites(prefs, sites);
    // After the click that removed it has ended (its chip goes).
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SettingsView::RebuildSites,
                                  weak_factory_.GetWeakPtr()));
  }

  // MARK: Boosts.

  void BuildBoosts() {
    auto* group = Group(SubPage(Tr(u"Boosts")));
    boosts_card_ = AddCard(group);
    Footnote(group,
             Tr(u"Un Boost change l’apparence d’un site : ses couleurs, sa "
                u"police, ce qu’il montre. Pour en faire un, ouvrez le site, "
                u"puis Boost dans le menu du site."));
    // Not from the event of a row that goes.
    pref_change_registrar_.Add(
        boosts::kBoostsPref, base::BindRepeating(
                                 [](SettingsView* self) {
                                   base::SequencedTaskRunner::
                                       GetCurrentDefault()
                                           ->PostTask(
                                               FROM_HERE,
                                               base::BindOnce(
                                                   &SettingsView::RebuildBoosts,
                                                   self->weak_factory_
                                                       .GetWeakPtr()));
                                 },
                                 base::Unretained(this)));
  }

  void RebuildBoosts() {
    if (!controller_) {
      return;
    }
    const std::vector<std::pair<std::string, boosts::Boost>> all =
        boosts::AllBoosts(controller_->profile()->GetPrefs()->GetDict(
            boosts::kBoostsPref));
    boosts_row_->SetCount(all.size());
    // The same rows, one of them turned on or off: its switch moves alone.
    std::vector<std::u16string> rows;
    for (const auto& [site, boost] : all) {
      rows.push_back(
          base::StrCat({base::UTF8ToUTF16(site), u"\n", BoostSummary(boost)}));
    }
    if (!all.empty() && rows == boost_rows_) {
      for (size_t i = 0; i < all.size(); ++i) {
        boost_switches_[i]->SetOn(all[i].second.enabled);
      }
      return;
    }
    boost_rows_ = std::move(rows);
    boost_switches_.clear();
    boosts_card_->RemoveAllChildViews();
    if (all.empty()) {
      Row(boosts_card_, Tr(u"Aucun Boost pour l’instant."), u"", nullptr);
    }
    for (const auto& [site, boost] : all) {
      auto row = std::make_unique<views::BoxLayoutView>();
      row->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
      row->SetInsideBorderInsets(gfx::Insets::TLBR(9, 14, 9, 10));
      row->SetBetweenChildSpacing(10);
      row->SetCrossAxisAlignment(
          views::BoxLayout::CrossAxisAlignment::kCenter);
      row->AddChildView(std::make_unique<LetterTile>(site));
      auto* texts =
          row->AddChildView(std::make_unique<views::BoxLayoutView>());
      texts->SetOrientation(views::BoxLayout::Orientation::kVertical);
      texts->SetBetweenChildSpacing(2);
      texts->SetCrossAxisAlignment(
          views::BoxLayout::CrossAxisAlignment::kStretch);
      row->SetFlexForView(texts, 1);
      const std::u16string name = base::UTF8ToUTF16(site);
      texts
          ->AddChildView(std::make_unique<ToneLabel>(&look_, name, Font(13),
                                                     Tone::kText))
          ->SetElideBehavior(gfx::ELIDE_TAIL);
      texts
          ->AddChildView(std::make_unique<ToneLabel>(
              &look_, BoostSummary(boost), Font(12), Tone::kSecondary))
          ->SetElideBehavior(gfx::ELIDE_TAIL);
      boost_switches_.push_back(row->AddChildView(std::make_unique<Switch>(
          &look_, name, boost.enabled,
          base::BindRepeating(&SettingsView::EnableBoost,
                              base::Unretained(this), site))));
      auto* remove = row->AddChildView(std::make_unique<IconButton>(
          &look_, Icon::kX, 22, 10, 6, Tr(u"Supprimer"),
          views::Button::PressedCallback()));
      remove->SetCallback(
          base::BindRepeating(&SettingsView::AskRemoveBoost,
                              base::Unretained(this), remove, site));
      boosts_card_->AddRow(std::move(row));
    }
    boosts_card_->PreferredSizeChanged();
  }

  void EnableBoost(const std::string& site, bool on) {
    if (!controller_) {
      return;
    }
    boosts::Boost boost = SiteBoost::Of(controller_->profile(), site);
    boost.enabled = on;
    SiteBoost::Save(controller_->profile(), site, boost);
  }

  // Asked first: what was hidden or written is lost.
  void AskRemoveBoost(views::View* button, const std::string& site) {
    if (BroMenu::ClosedJustNow()) {
      return;
    }
    BroMenu::ShowBelow(
        button,
        base::BindRepeating(
            [](base::WeakPtr<SpacesController> controller,
               const std::string& site) {
              BroMenu::Page page{.title = Tr(u"Supprimer ce Boost ?")};
              page.text = Tr(u"$1 retrouve l’apparence voulue par le site.",
                             {base::UTF8ToUTF16(site)});
              page.items.push_back(
                  {.text = Tr(u"Supprimer le Boost"),
                   .icon = Icon::kForget,
                   .run = base::BindRepeating(
                       [](base::WeakPtr<SpacesController> controller,
                          const std::string& site) {
                         if (controller) {
                           SiteBoost::Save(controller->profile(), site,
                                           boosts::Boost());
                         }
                       },
                       controller, site)});
              return page;
            },
            controller_, site),
        look_.accent);
  }

  // MARK: Profiles (space_profiles.h).

  static std::string Trimmed(std::u16string_view text) {
    return base::UTF16ToUTF8(
        base::TrimWhitespace(text, base::TRIM_ALL));
  }

  void BuildProfiles() {
    auto* group = Group(SubPage(Tr(u"Profils")));
    profiles_card_ = AddCard(group);
    auto add = std::make_unique<views::BoxLayoutView>();
    add->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
    add->SetInsideBorderInsets(gfx::Insets::VH(10, 14));
    add->SetBetweenChildSpacing(8);
    add->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    new_profile_ = add->AddChildView(std::make_unique<FieldBox>(
        &look_, Tr(u"Nom du profil, par ex. Travail"), 13, kControlHeight,
        /*chip=*/false, this));
    add->SetFlexForView(new_profile_, 1);
    add_profile_ = add->AddChildView(std::make_unique<PushButton>(
        &look_, Tr(u"Créer"),
        base::BindRepeating(&SettingsView::AddProfile, base::Unretained(this)),
        PushButton::Style::kFilled));
    add_profile_->SetEnabled(false);
    profile_add_row_ = std::move(add);
    Footnote(group,
             Tr(u"Les Spaces d’un même profil partagent leurs connexions. Pour "
                u"changer celui d’un Space, ouvrez son menu « ··· », puis "
                u"Profil."));
    // Not from the event of a row that goes.
    for (const char* pref :
         {spaces::kSpaceProfilesPref, spaces::kSpacesPref}) {
      pref_change_registrar_.Add(
          pref, base::BindRepeating(&SettingsView::RebuildProfilesSoon,
                                    base::Unretained(this)));
    }
  }

  void RebuildProfilesSoon() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SettingsView::RebuildProfiles,
                                  weak_factory_.GetWeakPtr()));
  }

  // The common profile, the others with their Spaces, then the add row.
  void RebuildProfiles() {
    if (!controller_) {
      return;
    }
    const std::vector<spaces::SpaceProfile> all = controller_->SpaceProfiles();
    const std::vector<spaces::Space> spaces =
        spaces::LoadSpaces(controller_->profile()->GetPrefs());
    std::vector<std::u16string> rows = {base::UTF8ToUTF16(renamed_profile_)};
    for (const spaces::SpaceProfile& each : all) {
      rows.push_back(base::UTF8ToUTF16(each.id + "\n" + each.name));
    }
    for (const spaces::Space& space : spaces) {
      rows.push_back(base::UTF8ToUTF16(space.name + "\n" + space.profile) +
                     base::NumberToString16(space.hue));
    }
    // The Spaces change often (a pinned site…): not a word being typed.
    if (rows == profile_rows_) {
      return;
    }
    profile_rows_ = std::move(rows);
    profiles_row_->SetCount(all.size());
    std::unique_ptr<views::View> add_row =
        profile_add_row_
            ? std::move(profile_add_row_)
            : profiles_card_->RemoveChildViewT(profile_added_row_.get());
    profile_added_row_ = nullptr;
    profile_name_ = nullptr;
    profiles_card_->RemoveAllChildViews();
    AddProfileRow({std::string(), base::UTF16ToUTF8(Tr(u"Commun"))}, spaces);
    for (const spaces::SpaceProfile& each : all) {
      AddProfileRow(each, spaces);
    }
    profile_added_row_ = profiles_card_->AddRow(std::move(add_row));
    profiles_card_->PreferredSizeChanged();
    if (profile_name_) {
      profile_name_->field()->RequestFocus();
      profile_name_->field()->SelectAll(false);
    }
  }

  void AddProfileRow(const spaces::SpaceProfile& profile,
                     const std::vector<spaces::Space>& spaces) {
    auto row = std::make_unique<views::BoxLayoutView>();
    row->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
    row->SetInsideBorderInsets(gfx::Insets::TLBR(9, 14, 9, 10));
    row->SetBetweenChildSpacing(8);
    row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    const std::u16string name = base::UTF8ToUTF16(profile.name);
    auto* what = row->AddChildView(std::make_unique<views::BoxLayoutView>());
    what->SetOrientation(views::BoxLayout::Orientation::kVertical);
    what->SetBetweenChildSpacing(6);
    what->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
    row->SetFlexForView(what, 1);
    const bool renamed = !profile.id.empty() && profile.id == renamed_profile_;
    if (renamed) {
      profile_name_ = what->AddChildView(std::make_unique<FieldBox>(
          &look_, Tr(u"Nom du profil"), 13, kControlHeight, /*chip=*/false,
          this));
      profile_name_->field()->SetText(name);
    } else {
      what->AddChildView(
              std::make_unique<ToneLabel>(&look_, name, Font(13), Tone::kText))
          ->SetElideBehavior(gfx::ELIDE_TAIL);
    }
    auto pills = std::make_unique<FlowView>(6, 6, kCardWidth - 14 - 10 - 64);
    for (const spaces::Space& space : spaces) {
      if (space.profile == profile.id) {
        pills->AddChildView(std::make_unique<SpacePill>(
            &look_, base::UTF8ToUTF16(space.name),
            spaces::AccentColor(space.hue)));
      }
    }
    if (pills->children().empty()) {
      what->AddChildView(std::make_unique<ToneLabel>(
          &look_, Tr(u"Aucun Space"), Font(12), Tone::kSecondary));
    } else {
      what->AddChildView(std::move(pills));
    }
    if (renamed) {
      row->AddChildView(std::make_unique<PushButton>(
          &look_, Tr(u"OK"),
          base::BindRepeating(&SettingsView::EndProfileRename,
                              base::Unretained(this))));
    } else if (!profile.id.empty()) {
      row->AddChildView(std::make_unique<IconButton>(
          &look_, Icon::kPencil, 24, 13, 6, Tr(u"Renommer"),
          base::BindRepeating(&SettingsView::StartProfileRename,
                              base::Unretained(this), profile.id)));
      auto* remove = row->AddChildView(std::make_unique<IconButton>(
          &look_, Icon::kX, 24, 10, 6, Tr(u"Supprimer"),
          views::Button::PressedCallback()));
      remove->SetCallback(base::BindRepeating(&SettingsView::AskDeleteProfile,
                                              base::Unretained(this), remove,
                                              profile));
    }
    profiles_card_->AddRow(std::move(row));
  }

  void AddProfile() {
    const std::string name = Trimmed(new_profile_->field()->GetText());
    if (!controller_ || name.empty()) {
      return;
    }
    new_profile_->field()->SetText(u"");
    add_profile_->SetEnabled(false);
    controller_->AddSpaceProfile(controller_->FreeProfileName(name));
  }

  void StartProfileRename(const std::string& id) {
    renamed_profile_ = id;
    RebuildProfilesSoon();
  }

  void EndProfileRename() {
    if (!profile_name_ || !controller_) {
      return;
    }
    const std::string name = Trimmed(profile_name_->field()->GetText());
    const std::string id = std::exchange(renamed_profile_, std::string());
    controller_->RenameSpaceProfile(id, name);
    RebuildProfilesSoon();
  }

  // Asked first: what it holds cannot be found again.
  void AskDeleteProfile(views::View* button,
                        const spaces::SpaceProfile& profile) {
    if (BroMenu::ClosedJustNow()) {
      return;
    }
    BroMenu::ShowBelow(
        button,
        base::BindRepeating(
            [](base::WeakPtr<SpacesController> controller,
               const spaces::SpaceProfile& profile) {
              BroMenu::Page page{.title = Tr(u"Supprimer ce profil ?")};
              page.text = Tr(
                  u"Ses connexions, son historique, ses mots de passe et ses "
                  u"extensions sont effacés de ce Mac. Ses Spaces passent au "
                  u"profil Commun, avec leurs onglets.");
              page.items.push_back(
                  {.text = Tr(u"Supprimer « $1 »",
                              {base::UTF8ToUTF16(profile.name)}),
                   .icon = Icon::kForget,
                   .run = base::BindRepeating(
                       [](base::WeakPtr<SpacesController> controller,
                          const std::string& id) {
                         if (controller) {
                           controller->DeleteSpaceProfile(id);
                         }
                       },
                       controller, profile.id)});
              return page;
            },
            controller_, profile),
        look_.accent);
  }

  // MARK: Links from other apps.

  // The rules (site or app → Space), then the add row.
  void RebuildRules() {
    if (!controller_) {
      return;
    }
    std::unique_ptr<views::View> add_row =
        rule_add_row_ ? std::move(rule_add_row_)
                      : rules_card_->RemoveChildViewT(add_row_.get());
    add_row_ = nullptr;
    rules_card_->RemoveAllChildViews();
    const std::vector<spaces::LinkRule> rules =
        spaces::LoadLinkRules(controller_->profile()->GetPrefs());
    rules_row_->SetCount(rules.size());
    if (rules.empty()) {
      auto empty = std::make_unique<ToneLabel>(
          &look_,
          Tr(u"Dans Little Bro, le menu du Space propose aussi de toujours y "
             u"ouvrir un site, ou les liens d’une app."),
          Font(12), Tone::kSecondary);
      empty->SetMultiLine(true);
      empty->SetLineHeight(16);
      empty->SetMaximumWidth(kCardWidth);
      empty->SetBorder(views::CreateEmptyBorder(kRowInsets));
      rules_card_->AddRow(std::move(empty));
    }
    for (size_t i = 0; i < rules.size(); ++i) {
      const spaces::LinkRule& rule = rules[i];
      const spaces::Space* space = nullptr;
      for (const spaces::Space& s : controller_->spaces()) {
        if (s.id == rule.space_id) {
          space = &s;
        }
      }
      auto row = std::make_unique<views::BoxLayoutView>();
      row->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
      row->SetInsideBorderInsets(gfx::Insets::TLBR(9, 14, 9, 10));
      row->SetBetweenChildSpacing(10);
      row->SetCrossAxisAlignment(
          views::BoxLayout::CrossAxisAlignment::kCenter);
      row->AddChildView(std::make_unique<LetterTile>(rule.label));
      auto* what = row->AddChildView(std::make_unique<ToneLabel>(
          &look_,
          rule.kind == spaces::LinkRule::Kind::kApp
              ? Tr(u"Liens de $1", {base::UTF8ToUTF16(rule.label)})
              : base::UTF8ToUTF16(rule.label),
          Font(13), Tone::kText));
      what->SetElideBehavior(gfx::ELIDE_TAIL);
      row->SetFlexForView(what, 1);
      row->AddChildView(
          std::make_unique<IconView>(&look_, Icon::kArrowRight, 12));
      row->AddChildView(std::make_unique<SpacePill>(
          &look_,
          space ? base::UTF8ToUTF16(space->name) : Tr(u"Space supprimé"),
          space ? spaces::AccentColor(space->hue) : look_.palette.tertiary));
      row->AddChildView(std::make_unique<IconButton>(
          &look_, Icon::kX, 22, 10, 6, Tr(u"Retirer"),
          base::BindRepeating(&SettingsView::RemoveRule,
                              base::Unretained(this), i)));
      rules_card_->AddRow(std::move(row));
    }
    add_row_ = rules_card_->AddRow(std::move(add_row));
    rules_card_->PreferredSizeChanged();
  }

  void AddRule() {
    if (!controller_) {
      return;
    }
    const std::string site = spaces::NormalizeSite(
        base::UTF16ToUTF8(rule_site_->field()->GetText()));
    const size_t index = rule_space_->selected();
    if (site.empty() || index >= controller_->spaces().size()) {
      rule_error_->SetText(
          Tr(u"Écrivez l’adresse d’un site, par ex. figma.com."));
      rule_error_->SetVisible(true);
      InvalidateLayout();
      return;
    }
    rule_error_->SetVisible(false);
    rule_site_->field()->SetText(u"");
    add_rule_->SetEnabled(false);
    PrefService* prefs = controller_->profile()->GetPrefs();
    std::vector<spaces::LinkRule> rules = spaces::LoadLinkRules(prefs);
    spaces::AddLinkRule(rules, {spaces::LinkRule::Kind::kSite, site, site,
                                controller_->spaces()[index].id});
    spaces::SaveLinkRules(prefs, rules);
  }

  void RemoveRule(size_t index) {
    // After the click that removed it has ended (its row goes).
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<SettingsView> self, size_t index) {
                         if (!self || !self->controller_) {
                           return;
                         }
                         PrefService* prefs =
                             self->controller_->profile()->GetPrefs();
                         std::vector<spaces::LinkRule> rules =
                             spaces::LoadLinkRules(prefs);
                         if (index < rules.size()) {
                           rules.erase(rules.begin() + index);
                           spaces::SaveLinkRules(prefs, rules);
                         }
                       },
                       weak_factory_.GetWeakPtr(), index));
  }

  // MARK: Updates.

  // Bro's own version, and Chromium's under it ("2026.11.3 (Chromium
  // 157.0.8103.26)"); a development build has only Chromium's.
  static std::u16string VersionText() {
    const std::u16string chromium =
        base::UTF8ToUTF16(version_info::GetVersionNumber());
    const base::Version bro = UpdateChecker::CurrentVersion();
    if (!bro.IsValid()) {
      return chromium;
    }
    return base::UTF8ToUTF16(UpdateChecker::VersionLabel(bro)) +
           u" (Chromium " + chromium + u")";
  }

  std::u16string UpdateStatus() const {
    if (!UpdateChecker::IsConfigured()) {
      return Tr(u"Version de développement : pas de recherche de mises à "
                u"jour.");
    }
    if (const std::optional<UpdateChecker::Update>& update =
            UpdateChecker::Get().update()) {
      const std::u16string label = base::UTF8ToUTF16(update->label);
      if (update->ready) {
        return Tr(u"Bro $1 est prêt : il s'installe au prochain lancement.",
                  {label});
      }
      if (UpdateChecker::Get().installs()) {
        return Tr(u"Bro $1 se télécharge…", {label});
      }
      return Tr(u"Bro $1 est disponible.", {label});
    }
    return Tr(u"Aucune nouvelle version trouvée pour l'instant.");
  }

  void CheckNow() {
    update_status_->SetText(Tr(u"Recherche…"));
    update_status_->SetVisible(true);
    UpdateChecker::Get().CheckByHand();
  }

  void Open(GURL url) {
    if (controller_) {
      controller_->OpenInNewTab(url);
    }
  }

  base::WeakPtr<SpacesController> controller_;
  Look look_;
  raw_ptr<ToneLabel> title_ = nullptr;
  raw_ptr<views::BoxLayoutView> tabs_ = nullptr;
  raw_ptr<views::ScrollView> scroll_ = nullptr;
  raw_ptr<views::BoxLayoutView> pages_ = nullptr;
  std::vector<raw_ptr<TabButton>> rows_;
  std::vector<std::u16string> titles_;
  // The panes and the pages opened from them, as they were built.
  struct ShownPage {
    raw_ptr<views::View> view;
    // Its pane's button in the bar.
    size_t row = 0;
    // The pane it was opened from; none: a pane.
    std::optional<size_t> parent;
    // Where it was scrolled when one of its pages opened.
    int scrolled = 0;
  };
  std::vector<ShownPage> shown_pages_;
  std::optional<size_t> shown_;
  // The pane being built.
  size_t pane_ = 0;
  std::vector<raw_ptr<ThemeChoice>> theme_choices_;
  raw_ptr<OpenRow> rules_row_ = nullptr;
  // Onglets et liens › Profils: what its rows show, the one being renamed.
  raw_ptr<OpenRow> profiles_row_ = nullptr;
  raw_ptr<Card> profiles_card_ = nullptr;
  std::vector<std::u16string> profile_rows_;
  std::string renamed_profile_;
  raw_ptr<FieldBox> profile_name_ = nullptr;
  raw_ptr<FieldBox> new_profile_ = nullptr;
  raw_ptr<PushButton> add_profile_ = nullptr;
  // As the rules' add row.
  std::unique_ptr<views::View> profile_add_row_;
  raw_ptr<views::View> profile_added_row_ = nullptr;
  raw_ptr<OpenRow> engine_row_ = nullptr;
  raw_ptr<OpenRow> boosts_row_ = nullptr;
  raw_ptr<OpenRow> watches_row_ = nullptr;
  raw_ptr<Switch> sync_switch_ = nullptr;
  raw_ptr<Switch> cookies_switch_ = nullptr;
  std::vector<raw_ptr<AddressChoice>> address_choices_;
  std::vector<raw_ptr<IconChoice>> app_icons_;
  raw_ptr<views::View> app_icon_group_ = nullptr;
  raw_ptr<ToneLabel> invite_detail_ = nullptr;
  raw_ptr<PushButton> invite_button_ = nullptr;
  // Sites web › Publicités et cookies.
  raw_ptr<ToneLabel> adblock_lists_ = nullptr;
  raw_ptr<PushButton> adblock_check_button_ = nullptr;
  bool adblock_asked_ = false;
  raw_ptr<UserFiltersField> filters_ = nullptr;
  raw_ptr<PushButton> save_filters_button_ = nullptr;
  raw_ptr<ToneLabel> filters_status_ = nullptr;
  // Général, while Bro isn't the default browser.
  raw_ptr<views::View> default_group_ = nullptr;
  raw_ptr<ToneLabel> default_detail_ = nullptr;
  raw_ptr<PushButton> default_button_ = nullptr;
  raw_ptr<Dot> sync_dot_ = nullptr;
  raw_ptr<ToneLabel> sync_state_ = nullptr;
  raw_ptr<ToneLabel> sync_devices_ = nullptr;
  raw_ptr<PushButton> sync_now_button_ = nullptr;
  raw_ptr<PushButton> delete_cloud_button_ = nullptr;
  bool confirm_delete_ = false;
  raw_ptr<ToneLabel> update_status_ = nullptr;
  // Intelligence › Connecter un assistant.
  raw_ptr<PushButton> claude_button_ = nullptr;
  raw_ptr<ToneLabel> claude_status_ = nullptr;
  raw_ptr<ToneLabel> claude_code_status_ = nullptr;
  raw_ptr<PushButton> check_button_ = nullptr;
  // The shortcuts the panes speak of, and the Raccourcis pane's colors.
  raw_ptr<views::BoxLayoutView> focus_keys_ = nullptr;
  raw_ptr<ToneLabel> focus_words_ = nullptr;
  base::RepeatingClosure refresh_shortcuts_;
  // Importer: its panel's groups, the card its rows go in.
  // Where ShowPage() finds them in `shown_pages_`.
  std::map<SettingsPage, size_t> places_;
  raw_ptr<views::View> import_area_ = nullptr;
  raw_ptr<Card> import_card_ = nullptr;
  std::unique_ptr<ImportPanel> import_panel_;
  raw_ptr<FlowView> sites_ = nullptr;
  raw_ptr<FieldBox> add_site_ = nullptr;
  raw_ptr<Card> rules_card_ = nullptr;
  // Boosts: the sites shown, with what each changes.
  raw_ptr<Card> boosts_card_ = nullptr;
  std::vector<std::u16string> boost_rows_;
  std::vector<raw_ptr<Switch>> boost_switches_;
  raw_ptr<Card> watches_card_ = nullptr;
  // The rules' add row: kept here until the first rebuild puts it in the
  // card, then always last in it.
  std::unique_ptr<views::View> rule_add_row_;
  raw_ptr<views::View> add_row_ = nullptr;
  raw_ptr<FieldBox> rule_site_ = nullptr;
  raw_ptr<PopupButton> rule_space_ = nullptr;
  raw_ptr<PushButton> add_rule_ = nullptr;
  raw_ptr<ToneLabel> rule_error_ = nullptr;
  raw_ptr<Card> engine_card_ = nullptr;
  PrefChangeRegistrar pref_change_registrar_;
  base::CallbackListSubscription update_subscription_;
  base::CallbackListSubscription adblock_subscription_;
  base::CallbackListSubscription sync_subscription_;
  base::CallbackListSubscription shortcuts_subscription_;
  base::WeakPtrFactory<SettingsView> weak_factory_{this};
};

BEGIN_METADATA(SettingsView)
END_METADATA

// The native frame, but its bar drags the window, except over a button or a
// field.
class SettingsFrameView : public views::NativeFrameViewMac {
 public:
  SettingsFrameView(views::Widget* widget, SettingsView* view)
      : views::NativeFrameViewMac(widget), view_(view) {}

  int NonClientHitTest(const gfx::Point& point) override {
    if (point.y() < kBarHeight && bounds().Contains(point) &&
        !view_->IsInteractiveAt(point)) {
      return HTCAPTION;
    }
    return views::NativeFrameViewMac::NonClientHitTest(point);
  }

 private:
  const raw_ptr<SettingsView> view_;
};

// The window (it owns its widget, as the onboarding's).
class SettingsWindow : public views::WidgetDelegate,
                       public views::WidgetObserver {
 public:
  explicit SettingsWindow(SpacesController* controller) {
    SetTitle(Tr(u"Réglages de Bro"));
    SetShowTitle(false);
    SetShowCloseButton(true);
    SetCanResize(false);
    SetCanMinimize(true);
    SetModalType(ui::mojom::ModalType::kNone);
    view_ = SetContentsView(std::make_unique<SettingsView>(controller));
    SetFrameViewFactory(base::BindRepeating(
        [](SettingsWindow* self,
           views::Widget* widget) -> std::unique_ptr<views::FrameView> {
          return std::make_unique<SettingsFrameView>(widget, self->view_);
        },
        base::Unretained(this)));
    widget_ = std::make_unique<views::Widget>();
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_WINDOW);
    params.delegate = this;
    params.name = "BroSettings";
    widget_->Init(std::move(params));
    observation_.Observe(widget_.get());
    PrepareSettingsWindow(widget_.get());
    widget_->CenterWindow(gfx::Size(kWidth, kHeight));
    widget_->Show();
  }
  ~SettingsWindow() override = default;

  static std::unique_ptr<SettingsWindow>& Instance() {
    static base::NoDestructor<std::unique_ptr<SettingsWindow>> instance;
    return *instance;
  }

  void Activate() { widget_->Activate(); }
  void ShowPage(SettingsPage page) { view_->ShowPage(page); }

  // views::WidgetObserver: closed by its button, Esc, or the app quitting.
  void OnWidgetDestroying(views::Widget* widget) override {
    observation_.Reset();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce([] { Instance().reset(); }));
  }

 private:
  raw_ptr<SettingsView> view_ = nullptr;
  std::unique_ptr<views::Widget> widget_;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
};

}  // namespace

void ShowBroSettings(SpacesController* controller) {
  if (SettingsWindow::Instance()) {
    SettingsWindow::Instance()->Activate();
    return;
  }
  SettingsWindow::Instance() = std::make_unique<SettingsWindow>(controller);
}

void ShowBroSettingsAt(SpacesController* controller, SettingsPage page) {
  ShowBroSettings(controller);
  SettingsWindow::Instance()->ShowPage(page);
}

}  // namespace bro
