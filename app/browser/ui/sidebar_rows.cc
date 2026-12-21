#include "bro/browser/ui/sidebar_rows.h"

#include <array>
#include <cmath>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/i18n/time_formatting.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "bro/browser/spaces/pinned_entries.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/apple_ai.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/downloads_button.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/sidebar_tab_row.h"
#include "bro/browser/ui/spaces_controller.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "components/vector_icons/vector_icons.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"

namespace bro {

namespace {

constexpr int kRowInset = 6;
constexpr int kTextInset = 14;  // Section labels line up with favicons.
constexpr int kFolderIndent = 22;  // Per nesting level, as tab rows.

SkColor Tertiary(bool dark) {
  return dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight;
}

std::unique_ptr<views::Label> MakeLabel(std::u16string text) {
  auto label = std::make_unique<views::Label>(std::move(text));
  // The mockup's 13 px (a plain label would be Chromium's 12).
  label->SetFontList(gfx::FontList());
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetAutoColorReadabilityEnabled(false);
  // Sits on translucent layers: no subpixel text.
  label->SetSubpixelRenderingEnabled(false);
  label->SetCanProcessEventsWithinSubtree(false);
  return label;
}

// `hover`: its hover animation's value (pressed: whole).
void PaintHover(views::Button* button,
                double hover,
                gfx::Canvas* canvas,
                int inset = kRowInset) {
  if (button->GetState() == views::Button::STATE_PRESSED) {
    hover = 1;
  }
  if (hover <= 0) {
    return;
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(motion::Part(
      IsDarkTheme(button) ? tokens::kHoverDark : tokens::kHoverLight, hover));
  gfx::RectF rect(button->GetLocalBounds());
  rect.Inset(gfx::InsetsF::VH(1, inset));
  canvas->DrawRoundRect(rect, tokens::kRadiusRow, flags);
}

// "Nettoyer": the mockup's 11 px tertiary text, 6 px either side, on a
// rounded tint when hovered.
class TextAction : public views::Button {
  METADATA_HEADER(TextAction, views::Button)

 public:
  TextAction(PressedCallback callback, std::u16string text)
      : views::Button(std::move(callback)), text_(std::move(text)) {
    GetViewAccessibility().SetName(text_);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(gfx::GetStringWidth(text_, Font()) + 12, 20);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(dark ? tokens::kHoverDark : tokens::kHoverLight);
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 5, flags);
    }
    canvas->DrawStringRectWithFlags(
        text_, Font(), Tertiary(dark), GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  static gfx::FontList Font() {
    return gfx::FontList().DeriveWithSizeDelta(-2);
  }

  const std::u16string text_;
};

BEGIN_METADATA(TextAction)
END_METADATA

}  // namespace

bool IsDarkTheme(const views::View* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(
             view->GetColorProvider()->GetColor(ui::kColorWindowBackground));
}

void AnimateIconHover(views::View* icon,
                      bool hovered,
                      float scale,
                      float degrees) {
  if (!icon || icon->bounds().IsEmpty()) {
    return;
  }
  if (gfx::Animation::PrefersReducedMotion()) {
    if (icon->layer()) {
      icon->DestroyLayer();
    }
    return;
  }
  if (!hovered && !icon->layer()) {
    return;
  }
  if (!icon->layer()) {
    icon->SetPaintToLayer();
    icon->layer()->SetFillsBoundsOpaquely(false);
  }
  // Around its center.
  auto at = [icon](float s, float deg) {
    const float x = icon->width() / 2.0f;
    const float y = icon->height() / 2.0f;
    gfx::Transform transform;
    transform.Translate(x, y);
    transform.Rotate(deg);
    transform.Scale(s, s);
    transform.Translate(-x, -y);
    return transform;
  };
  views::AnimationBuilder builder;
  builder.SetPreemptionStrategy(
      ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET);
  if (hovered) {
    // A spring's: past the target, then back to it.
    builder.Once()
        .SetDuration(base::Milliseconds(170))
        .SetTransform(icon, at(scale + (scale - 1) * 0.4f, degrees * 1.4f),
                      gfx::Tween::EASE_OUT)
        .Then()
        .SetDuration(base::Milliseconds(160))
        .SetTransform(icon, at(scale, degrees), gfx::Tween::EASE_IN_OUT);
    return;
  }
  // Back, then flat again (no layer) once still.
  builder
      .OnEnded(base::BindOnce(
          [](std::unique_ptr<views::ViewTracker> tracker) {
            if (views::View* view = tracker->view()) {
              view->DestroyLayer();
            }
          },
          std::make_unique<views::ViewTracker>(icon)))
      .Once()
      .SetDuration(base::Milliseconds(220))
      .SetTransform(icon, gfx::Transform(), gfx::Tween::EASE_OUT);
}

// SectionHeader ---------------------------------------------------------------

SectionHeader::SectionHeader(std::u16string title,
                             std::u16string action_label,
                             std::u16string action_tooltip,
                             base::RepeatingClosure action,
                             BroMenu::PageFactory menu,
                             const SpacesController* controller)
    : menu_(std::move(menu)), controller_(controller) {
  if (!action) {
    action = base::BindRepeating(&SectionHeader::ShowMenuBelowAction,
                                 base::Unretained(this));
  }
  title_ = AddChildView(MakeLabel(std::move(title)));
  title_->SetFontList(gfx::FontList()
                          .DeriveWithSizeDelta(-2)
                          .DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
  if (action_label.empty()) {
    auto button = views::CreateVectorImageButtonWithNativeTheme(
        std::move(action), kAddIcon, 13);
    button->SetTooltipText(action_tooltip);
    action_ = AddChildView(std::move(button));
  } else {
    auto button =
        std::make_unique<TextAction>(std::move(action), action_label);
    button->SetTooltipText(action_tooltip);
    action_ = AddChildView(std::move(button));
  }
  if (menu_) {
    set_context_menu_controller(this);
  }
}

SectionHeader::~SectionHeader() = default;

gfx::Size SectionHeader::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(available_size.width().value_or(0), kHeight);
}

void SectionHeader::Layout(PassKey) {
  // The mockup: "+" in a 20 px square 9 px from the edge, "Nettoyer" 8 px
  // from it; the label 2 px under the middle.
  const bool icon = !views::IsViewClass<TextAction>(action_);
  const gfx::Size action = icon ? gfx::Size(20, 20) : action_->GetPreferredSize();
  const int action_width = std::min(action.width(), width() / 2);
  action_->SetBounds(width() - (icon ? 9 : 8) - action_width,
                     (height() - action.height()) / 2, action_width,
                     action.height());
  title_->SetBounds(kTextInset, 2, action_->x() - kTextInset - 4, height());
}

void SectionHeader::OnThemeChanged() {
  views::View::OnThemeChanged();
  title_->SetEnabledColor(Tertiary(IsDarkTheme(this)));
  action_->SchedulePaint();
}

void SectionHeader::ShowMenuBelowAction() {
  if (menu_ && action_) {
    BroMenu::ShowBelow(action_, menu_,
                       spaces::AccentColor(controller_->active_space().hue));
  }
}

void SectionHeader::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  BroMenu::ShowAt(this, point, menu_,
                  spaces::AccentColor(controller_->active_space().hue));
}

BEGIN_METADATA(SectionHeader)
END_METADATA

// TopicHeader -----------------------------------------------------------------

TopicHeader::TopicHeader(SpacesController* controller, std::string topic)
    : controller_(controller), topic_(std::move(topic)) {
  const std::u16string title = base::UTF8ToUTF16(topic_);
  title_ = AddChildView(MakeLabel(base::i18n::ToUpper(title)));
  title_->SetFontList(gfx::FontList()
                          .DeriveWithSizeDelta(-3)
                          .DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
  title_->SetTooltipText(title);
  rename_ = AddChildView(std::make_unique<CardIconButton>(
      Icon::kPencil, Tr(u"Renommer la catégorie"),
      base::BindRepeating(&TopicHeader::StartRename, base::Unretained(this))));
  remove_ = AddChildView(std::make_unique<CardIconButton>(
      Icon::kX, Tr(u"Supprimer la catégorie (ses onglets restent)"),
      base::BindRepeating(&TopicHeader::Remove, base::Unretained(this))));
  rename_->SetVisible(false);
  remove_->SetVisible(false);
  SetNotifyEnterExitOnChild(true);
  set_context_menu_controller(this);
}

TopicHeader::~TopicHeader() = default;

gfx::Size TopicHeader::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(available_size.width().value_or(0), 26);
}

void TopicHeader::Layout(PassKey) {
  // Close to its first tab, away from what is above; the buttons centered
  // on the title, × at the row's right edge as a tab's.
  constexpr int kButton = 20;
  const int cy = 17;
  remove_->SetBounds(width() - 8 - kButton, cy - kButton / 2, kButton,
                     kButton);
  rename_->SetBounds(remove_->x() - kButton, cy - kButton / 2, kButton,
                     kButton);
  const int right = remove_->GetVisible() ? rename_->x() - 4 : width() - 8;
  title_->SetBounds(kTextInset, 9, std::max(0, right - kTextInset), 16);
  if (rename_field_) {
    rename_field_->SetBounds(kTextInset - 4, cy - 11,
                             std::max(0, width() - 8 - kTextInset + 4), 22);
  }
}

void TopicHeader::OnThemeChanged() {
  views::View::OnThemeChanged();
  title_->SetEnabledColor(Tertiary(IsDarkTheme(this)));
}

void TopicHeader::OnPaintBackground(gfx::Canvas* canvas) {
  if (!drop_highlight_) {
    return;
  }
  // As a folder a row goes into: accent at 16 % and a 1.5 px accent ring.
  gfx::RectF rect(GetLocalBounds());
  rect.Inset(gfx::InsetsF::TLBR(5, kRowInset, 0, kRowInset));
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(SkColorSetA(*drop_highlight_, 0x29));
  canvas->DrawRoundRect(rect, tokens::kRadiusRow, flags);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(1.5f);
  flags.setColor(*drop_highlight_);
  rect.Inset(0.75f);
  canvas->DrawRoundRect(rect, tokens::kRadiusRow, flags);
}

void TopicHeader::SetDropHighlight(std::optional<SkColor> accent) {
  if (drop_highlight_ != accent) {
    drop_highlight_ = accent;
    SchedulePaint();
  }
}

void TopicHeader::OnMouseEntered(const ui::MouseEvent& event) {
  UpdateHover(true);
}

void TopicHeader::OnMouseExited(const ui::MouseEvent& event) {
  UpdateHover(false);
}

void TopicHeader::UpdateHover(bool hovered) {
  hovered = hovered && !rename_field_;
  if (remove_->GetVisible() != hovered) {
    rename_->SetVisible(hovered);
    remove_->SetVisible(hovered);
    InvalidateLayout();
  }
}

void TopicHeader::StartRename() {
  if (rename_field_) {
    return;
  }
  UpdateHover(false);
  rename_field_ = AddChildView(std::make_unique<InlineRenameField>(
      base::UTF8ToUTF16(topic_), Tr(u"Nom de la catégorie"),
      spaces::AccentColor(controller_->active_space().hue),
      /*semibold=*/false,
      base::BindOnce(&TopicHeader::EndRename, weak_factory_.GetWeakPtr())));
  title_->SetVisible(false);
  InvalidateLayout();
  rename_field_->Begin();
}

void TopicHeader::EndRename(std::optional<std::u16string> text) {
  if (!rename_field_) {
    return;
  }
  RemoveChildViewT(rename_field_.ExtractAsDangling());
  title_->SetVisible(true);
  InvalidateLayout();
  if (text) {
    // Posted: it rebuilds the list (and deletes this header).
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&SpacesController::RenameTopic,
                       controller_->GetWeakPtr(), topic_,
                       base::UTF16ToUTF8(*text)));
  }
}

void TopicHeader::Remove() {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SpacesController::Ungroup,
                                controller_->GetWeakPtr(), topic_));
}

void TopicHeader::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  BroMenu::ShowAt(this, point,
                  base::BindRepeating(&TopicHeader::MenuPage,
                                      weak_factory_.GetWeakPtr()),
                  spaces::AccentColor(controller_->active_space().hue));
}

// static
BroMenu::Page TopicHeader::MenuPage(base::WeakPtr<TopicHeader> header) {
  BroMenu::Page page;
  if (!header) {
    return page;
  }
  page.items.push_back(
      {.text = Tr(u"Renommer…"),
       .icon = Icon::kPencil,
       .run = base::BindRepeating(&TopicHeader::StartRename, header)});
  page.items.push_back(
      {.text = Tr(u"Supprimer la catégorie"),
       .icon = Icon::kUnsplit,
       .run = base::BindRepeating(&TopicHeader::Remove, header)});
  page.items.push_back(
      {.text = Tr(u"Fermer les onglets de la catégorie"),
       .icon = Icon::kX,
       .run = base::BindRepeating(&SpacesController::CloseTopic,
                                  header->controller_->GetWeakPtr(),
                                  header->topic_),
       .separator_before = true});
  return page;
}

BEGIN_METADATA(TopicHeader)
END_METADATA

// SidebarDivider --------------------------------------------------------------

namespace {

// "Rangement…": the size of "Nettoyer" (11 px).
gfx::FontList TidyFont() {
  return gfx::FontList().DeriveWithSizeDelta(-2);
}

}  // namespace

SidebarDivider::SidebarDivider() = default;

SidebarDivider::SidebarDivider(base::RepeatingClosure clean,
                               TidyCallback tidy,
                               BroMenu::PageFactory menu,
                               const SpacesController* controller)
    : tidy_callback_(std::move(tidy)),
      menu_(std::move(menu)),
      controller_(controller) {
  auto button = std::make_unique<TextAction>(std::move(clean), Tr(u"Nettoyer"));
  button->SetTooltipText(Tr(u"Fermer les onglets d'aujourd'hui"));
  clean_ = AddChildView(std::move(button));
  clean_->SetVisible(false);
  // With Apple's model only (macOS 26).
  if (tidy_callback_ && ai::IsSupported()) {
    auto tidy_button = std::make_unique<TextAction>(
        base::BindRepeating(&SidebarDivider::StartTidy,
                            base::Unretained(this)),
        Tr(u"Ranger"));
    tidy_button->SetTooltipText(
        Tr(u"Regrouper les onglets d'aujourd'hui par sujet"));
    tidy_ = AddChildView(std::move(tidy_button));
    tidy_->SetVisible(false);
    // Development aid: --bro-tidy-test=S presses "Ranger" S seconds after
    // the first divider shows.
    // (Each divider tries: the first still shown then presses it.)
    static bool tested = false;
    int seconds = 0;
    if (!tested &&
        base::StringToInt(
            base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                "bro-tidy-test"),
            &seconds)) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<SidebarDivider> self) {
                if (self && !tested) {
                  tested = true;
                  self->StartTidy();
                }
              },
              weak_factory_.GetWeakPtr()),
          base::Seconds(seconds));
    }
  }
  SetNotifyEnterExitOnChild(true);
  if (menu_) {
    set_context_menu_controller(this);
  }
}

SidebarDivider::~SidebarDivider() = default;

gfx::Size SidebarDivider::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  // The line 10 px under the last pinned row and 11 px over the first of
  // today's (the mockup's, its section title gone).
  return gfx::Size(available_size.width().value_or(0), 22);
}

void SidebarDivider::Layout(PassKey) {
  if (clean_) {
    const gfx::Size size = clean_->GetPreferredSize();
    clean_->SetBounds(width() - 8 - size.width(),
                      10 - size.height() / 2, size.width(), size.height());
  }
  if (tidy_) {
    const gfx::Size size = tidy_->GetPreferredSize();
    tidy_->SetBounds(clean_->x() - 2 - size.width(), clean_->y(), size.width(),
                     size.height());
  }
}

void SidebarDivider::OnPaint(gfx::Canvas* canvas) {
  const bool dark = IsDarkTheme(this);
  if (tidying_) {
    // While Apple Intelligence sorts, the line becomes a small wave running
    // to the right (grown in, its ends tapered; still when the system asks
    // for less motion), then "Rangement…" where "Nettoyer" ends, breathing
    // slowly. Done, the plain line comes back at once.
    const std::u16string text = Tr(u"Rangement…");
    const int text_width = gfx::GetStringWidth(text, TidyFont());
    const int text_x = width() - 8 - text_width;
    const bool moving = gfx::Animation::ShouldRenderRichAnimation();
    const double seconds =
        moving ? (base::TimeTicks::Now() - tidy_start_).InSecondsF() : 1.0;
    const float left = kTextInset;
    const float right = std::max(left, static_cast<float>(text_x - 6));
    constexpr float kAmplitude = 2.0f;
    constexpr float kWavelength = 14.0f;
    constexpr float kTaper = 10.0f;
    const float grown = static_cast<float>(gfx::Tween::CalculateValue(
        gfx::Tween::EASE_OUT, std::min(1.0, seconds / 0.22)));
    const float phase = static_cast<float>(seconds * 2 * M_PI / 0.9);
    SkPathBuilder wave;
    for (float x = left; x <= right; x += 1.0f) {
      const float edge =
          std::min({1.0f, (x - left) / kTaper, (right - x) / kTaper});
      const float taper = edge * edge * (3 - 2 * edge);
      const float y =
          10.5f + kAmplitude * grown * taper *
                      std::sin((x - left) * 2 * M_PI / kWavelength - phase);
      if (x == left) {
        wave.moveTo(x, y);
      } else {
        wave.lineTo(x, y);
      }
    }
    cc::PaintFlags line;
    line.setAntiAlias(true);
    line.setStyle(cc::PaintFlags::kStroke_Style);
    line.setStrokeWidth(1.2f);
    line.setStrokeCap(cc::PaintFlags::kRound_Cap);
    line.setStrokeJoin(cc::PaintFlags::kRound_Join);
    // The hairline's color, a little stronger: a 1 px wave reads lighter.
    const SkColor hair = dark ? tokens::kHairDark : tokens::kHairLight;
    line.setColor(SkColorSetA(hair, std::min<U8CPU>(255, SkColorGetA(hair) * 2 + 8)));
    canvas->DrawPath(wave.detach(), line);
    float alpha = 1.0f;
    if (moving) {
      alpha = 0.55f + 0.45f * static_cast<float>(
                                  0.5 + 0.5 * std::cos(seconds * 2 * M_PI / 1.6));
    }
    canvas->DrawStringRectWithFlags(
        text, TidyFont(),
        SkColorSetA(Tertiary(dark), static_cast<U8CPU>(
                                         SkColorGetA(Tertiary(dark)) * alpha)),
        gfx::Rect(text_x, 0, text_width, 20),
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    return;
  }
  // Under the pointer, the line stops 6 px before "Ranger" / "Nettoyer".
  const views::View* first = tidy_ && tidy_->GetVisible() ? tidy_.get()
                                                          : clean_.get();
  const int right = first && first->GetVisible() ? first->x() - 6
                                                 : width() - kTextInset;
  canvas->FillRect(gfx::Rect(kTextInset, 10, std::max(0, right - kTextInset), 1),
                   dark ? tokens::kHairDark : tokens::kHairLight);
}

void SidebarDivider::OnMouseEntered(const ui::MouseEvent& event) {
  UpdateHover(true);
}

void SidebarDivider::OnMouseExited(const ui::MouseEvent& event) {
  // Not when the pointer goes onto "Nettoyer": it stays inside.
  UpdateHover(false);
}

void SidebarDivider::UpdateHover(bool hovered) {
  if (!clean_) {
    return;
  }
  hovered = hovered && !tidying_;
  if (clean_->GetVisible() != hovered) {
    clean_->SetVisible(hovered);
    if (tidy_) {
      tidy_->SetVisible(hovered);
    }
    SchedulePaint();
  }
}

void SidebarDivider::StartTidy() {
  if (tidying_ || !tidy_callback_) {
    return;
  }
  tidying_ = true;
  tidy_start_ = base::TimeTicks::Now();
  UpdateHover(false);
  // "Rangement…" breathes.
  frame_timer_.Start(FROM_HERE, base::Milliseconds(33),
                     base::BindRepeating(&SidebarDivider::SchedulePaint,
                                         base::Unretained(this)));
  tidy_callback_.Run(base::BindOnce(
      [](base::WeakPtr<SidebarDivider> self, bool tidied) {
        if (base::CommandLine::ForCurrentProcess()->HasSwitch(
                "bro-tidy-test")) {
          LOG(ERROR) << "Bro tidy-test: " << (tidied ? "rangé" : "rien");
        }
        if (self) {
          self->EndTidy();
        }
      },
      weak_factory_.GetWeakPtr()));
}

void SidebarDivider::EndTidy() {
  tidying_ = false;
  frame_timer_.Stop();
  UpdateHover(IsMouseHovered());
  SchedulePaint();
}

void SidebarDivider::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  BroMenu::ShowAt(this, point, menu_,
                  spaces::AccentColor(controller_->active_space().hue));
}

BEGIN_METADATA(SidebarDivider)
END_METADATA

// NewTabRow -------------------------------------------------------------------

NewTabRow::NewTabRow(PressedCallback callback)
    : views::Button(std::move(callback)) {
  motion::FadeHover(this);
  label_ = AddChildView(MakeLabel(Tr(u"Nouvel onglet")));
  shortcut_ =
      AddChildView(MakeLabel(shortcuts::ShortcutLabel(IDC_NEW_TAB)));
  shortcut_->SetFontList(gfx::FontList().DeriveWithSizeDelta(-2));
  shortcut_changed_ =
      shortcuts::ShortcutService::Get().RegisterOnChanged(base::BindRepeating(
          [](NewTabRow* self) {
            self->shortcut_->SetText(shortcuts::ShortcutLabel(IDC_NEW_TAB));
            self->InvalidateLayout();
          },
          base::Unretained(this)));
  GetViewAccessibility().SetName(Tr(u"Nouvel onglet"));
}

NewTabRow::~NewTabRow() = default;

void NewTabRow::SetCompact(bool compact) {
  compact_ = compact;
  label_->SetVisible(!compact);
  shortcut_->SetVisible(!compact);
  SchedulePaint();
}

gfx::Size NewTabRow::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(available_size.width().value_or(0), SidebarTabRow::kHeight);
}

void NewTabRow::Layout(PassKey) {
  const int shortcut_width = shortcut_->GetPreferredSize().width();
  shortcut_->SetBounds(width() - kRowInset - 8 - shortcut_width, 0,
                       shortcut_width, height());
  const int x = kRowInset + 8 + 16 + 8;
  label_->SetBounds(x, 0, std::max(0, shortcut_->x() - x - 4), height());
}

void NewTabRow::OnThemeChanged() {
  views::Button::OnThemeChanged();
  label_->SetEnabledColor(Tertiary(IsDarkTheme(this)));
  shortcut_->SetEnabledColor(Tertiary(IsDarkTheme(this)));
}

void NewTabRow::PaintButtonContents(gfx::Canvas* canvas) {
  PaintHover(this, hover_animation().GetCurrentValue(), canvas);
  // A plain "+" drawn with two strokes, centered on the favicon column.
  cc::PaintFlags plus;
  plus.setAntiAlias(true);
  plus.setStrokeWidth(1.5f);
  plus.setStyle(cc::PaintFlags::kStroke_Style);
  plus.setColor(Tertiary(IsDarkTheme(this)));
  const int cx = compact_ ? width() / 2 : kRowInset + 8 + 8;
  const int cy = height() / 2;
  canvas->DrawLine(gfx::PointF(cx - 5, cy), gfx::PointF(cx + 5, cy), plus);
  canvas->DrawLine(gfx::PointF(cx, cy - 5), gfx::PointF(cx, cy + 5), plus);
}

BEGIN_METADATA(NewTabRow)
END_METADATA

// Archive dates ---------------------------------------------------------------

namespace {

// "3 h", "12 min", "2 j": how long ago a tab was archived.
std::u16string Ago(base::Time time) {
  const base::TimeDelta ago = base::Time::Now() - time;
  if (ago < base::Hours(1)) {
    return Tr(u"$1 min",
              {base::NumberToString16(std::max<int64_t>(1, ago.InMinutes()))});
  }
  if (ago < base::Days(1)) {
    return Tr(u"$1 h", {base::NumberToString16(ago.InHours())});
  }
  return Tr(u"$1 j", {base::NumberToString16(ago.InDays())});
}

// How many calendar days before today `time` is (0: today, 1: yesterday).
int DaysBefore(base::Time time) {
  const base::TimeDelta gap =
      base::Time::Now().LocalMidnight() - time.LocalMidnight();
  // Rounded: a change of hour makes a day 23 or 25 hours long.
  return std::max<int64_t>(0, (gap.InHours() + 12) / 24);
}

}  // namespace

std::u16string DaySection(base::Time time) {
  const int days = DaysBefore(time);
  if (days == 0) {
    return Tr(u"Aujourd'hui");
  }
  if (days == 1) {
    return Tr(u"Hier");
  }
  if (days < 7) {
    static constexpr std::array<const char16_t*, 7> kDays = {
        u"Dimanche", u"Lundi",    u"Mardi",  u"Mercredi",
        u"Jeudi",    u"Vendredi", u"Samedi"};
    base::Time::Exploded exploded;
    time.LocalExplode(&exploded);
    return Tr(kDays.at(exploded.day_of_week));
  }
  return Tr(u"Plus ancien");
}

// Beside a tab: how long ago today, the time on the days of the week (their
// group gives the day), how many days ago before.
std::u16string ArchivedWhen(base::Time time) {
  const int days = DaysBefore(time);
  if (days == 0) {
    return Ago(time);
  }
  if (days < 7) {
    return base::TimeFormatTimeOfDay(time);
  }
  return Ago(time);
}

// FolderRow -------------------------------------------------------------------

namespace {
}  // namespace

FolderRow::FolderRow(SpacesController* controller,
                     std::string folder_id,
                     int indent)
    : views::Button(base::BindRepeating(
          [](FolderRow* row) {
            row->controller_->ToggleFolder(row->folder_id_);
          },
          base::Unretained(this))),
      controller_(controller),
      folder_id_(std::move(folder_id)),
      indent_(indent) {
  motion::FadeHover(this);
  set_context_menu_controller(this);
  title_ = AddChildView(MakeLabel(u""));
  count_ = AddChildView(MakeLabel(u""));
  count_->SetFontList(gfx::FontList().DeriveWithSizeDelta(-2));
}

FolderRow::~FolderRow() = default;

void FolderRow::Update(bool compact) {
  compact_ = compact;
  const spaces::PinnedEntry* folder =
      spaces::FindEntry(controller_->active_space().pinned, folder_id_);
  if (!folder) {
    return;
  }
  const bool dark = IsDarkTheme(this);
  const SkColor text = dark ? tokens::kTextDark : tokens::kTextLight;
  expanded_ = folder->expanded;
  // Closed: its sites' news show on it.
  news_ = false;
  if (!expanded_) {
    std::vector<const spaces::PinnedEntry*> inside = {folder};
    while (!inside.empty() && !news_) {
      const spaces::PinnedEntry* entry = inside.back();
      inside.pop_back();
      for (const spaces::PinnedEntry& child : entry->children) {
        if (child.is_folder()) {
          inside.push_back(&child);
        } else if (tabs::TabInterface* tab =
                       controller_->SharedTabForEntry(child.id);
                   tab && controller_->StateOf(tab).news) {
          news_ = true;
        }
      }
    }
  }
  folder_color_ = folder->hue ? spaces::AccentColor(*folder->hue)
                  : dark      ? tokens::kTextSecondaryDark
                              : tokens::kTextSecondaryLight;
  if (!rename_field_) {
    title_->SetText(base::UTF8ToUTF16(folder->title));
  }
  title_->SetEnabledColor(text);
  // No count: the folder's title only.
  count_->SetText(u"");
  GetViewAccessibility().SetName(base::UTF8ToUTF16(folder->title));
  title_->SetVisible(!compact && !rename_field_);
  count_->SetVisible(false);
  InvalidateLayout();
  SchedulePaint();
}

gfx::Size FolderRow::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(available_size.width().value_or(0), SidebarTabRow::kHeight);
}

bool FolderRow::OnMousePressed(const ui::MouseEvent& event) {
  if (event.IsOnlyLeftMouseButton()) {
    press_point_ = event.location();
  }
  return views::Button::OnMousePressed(event);
}

bool FolderRow::OnMouseDragged(const ui::MouseEvent& event) {
  if (!drag_delegate_ || !event.IsOnlyLeftMouseButton() || compact_ ||
      rename_field_) {
    return views::Button::OnMouseDragged(event);
  }
  if (!dragging_ && !ExceededDragThreshold(event.location() - press_point_)) {
    return views::Button::OnMouseDragged(event);
  }
  if (!dragging_) {
    dragging_ = true;
    SetState(STATE_NORMAL);
  }
  gfx::Point point = event.location();
  views::View::ConvertPointToScreen(this, &point);
  drag_delegate_->OnFolderDragged(this, point);
  return true;
}

void FolderRow::OnMouseReleased(const ui::MouseEvent& event) {
  if (!dragging_) {
    views::Button::OnMouseReleased(event);
    return;
  }
  // A drop, not a click (which would open or close the folder).
  dragging_ = false;
  gfx::Point point = event.location();
  views::View::ConvertPointToScreen(this, &point);
  drag_delegate_->OnFolderDropped(this, point);
}

void FolderRow::OnMouseCaptureLost() {
  if (dragging_) {
    dragging_ = false;
    drag_delegate_->OnFolderDragCanceled(this);
    return;
  }
  views::Button::OnMouseCaptureLost();
}

gfx::Rect FolderRow::IconBounds() const {
  const int cy = height() / 2;
  if (compact_) {
    return gfx::Rect((width() - 16) / 2, cy - 8, 16, 16);
  }
  // Chevron 4 px into the row, then the folder: larger than the icons of its
  // tabs, which are centered under it (SidebarTabRow::FaviconBounds()).
  return gfx::Rect(kRowInset + 4 + kFolderIndent * indent_ + 14 + 4, cy - 10,
                   20, 20);
}

void FolderRow::Layout(PassKey) {
  const int cy = height() / 2;
  if (compact_) {
    return;
  }
  const int count_width = count_->GetPreferredSize().width();
  count_->SetBounds(width() - kRowInset - (in_card_ ? 4 : 0) - 8 - count_width,
                    0, count_width, height());
  const int title_x = IconBounds().right() + 5;
  const gfx::Rect title(title_x, 0,
                        std::max(0, count_->x() - title_x - 4), height());
  title_->SetBoundsRect(title);
  if (rename_field_) {
    // margin-left: -4px
    rename_field_->SetBounds(title.x() - 4, cy - 11, title.width() + 4, 22);
  }
}

void FolderRow::PaintButtonContents(gfx::Canvas* canvas) {
  // The mockup's chevron (turned a quarter when open) and filled folder.
  if (!compact_) {
    const gfx::RectF chevron(kRowInset + 4 + kFolderIndent * indent_,
                             height() / 2.0f - 7, 14, 14);
    const SkColor tertiary = Tertiary(IsDarkTheme(this));
    if (expanded_) {
      gfx::ScopedCanvas scoped(canvas);
      const gfx::PointF c = chevron.CenterPoint();
      canvas->Translate(gfx::Vector2d(c.x(), c.y()));
      canvas->sk_canvas()->rotate(90);
      PaintIcon(canvas, Icon::kChevron, gfx::RectF(-5.5f, -5.5f, 11, 11),
                tertiary);
    } else {
      PaintIcon(canvas, Icon::kChevron,
                gfx::RectF(chevron.x() + 1.5f, chevron.y() + 1.5f, 11, 11),
                tertiary);
    }
  }
  const gfx::Rect icon = IconBounds();
  const gfx::PointF dot(icon.right() - 1, icon.y() + 2);
  {
    gfx::ScopedCanvas scoped(canvas);
    if (news_) {
      ClipNewsDotGap(canvas, dot, 3);
    }
    PaintIcon(canvas, expanded_ ? Icon::kFolderOpen : Icon::kFolderClosed,
              gfx::RectF(icon), folder_color_);
  }
  if (news_) {
    PaintNewsDot(canvas, dot, IsDarkTheme(this), 3);
  }
}

void FolderRow::SetDropHighlight(std::optional<SkColor> accent) {
  if (drop_highlight_ != accent) {
    drop_highlight_ = accent;
    SchedulePaint();
  }
}

void FolderRow::SetInCard(bool in_card) {
  if (in_card_ != in_card) {
    in_card_ = in_card;
    InvalidateLayout();
    SchedulePaint();
  }
}

void FolderRow::OnPaintBackground(gfx::Canvas* canvas) {
  const int inset = kRowInset + (in_card_ ? 4 : 0);
  if (!drop_highlight_) {
    PaintHover(this, hover_animation().GetCurrentValue(), canvas, inset);
    return;
  }
  // Design: accent at 16 % and a 1.5 px accent ring.
  gfx::RectF rect(GetLocalBounds());
  rect.Inset(gfx::InsetsF::VH(1, inset));
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(SkColorSetA(*drop_highlight_, 0x29));
  canvas->DrawRoundRect(rect, tokens::kRadiusRow, flags);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(1.5f);
  flags.setColor(*drop_highlight_);
  rect.Inset(0.75f);
  canvas->DrawRoundRect(rect, tokens::kRadiusRow, flags);
}

void FolderRow::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  BroMenu::ShowAt(this, point,
                  base::BindRepeating(&FolderRow::MenuPage,
                                      weak_factory_.GetWeakPtr()),
                  spaces::AccentColor(controller_->active_space().hue));
}

// static
BroMenu::Page FolderRow::MenuPage(base::WeakPtr<FolderRow> row) {
  BroMenu::Page page;
  if (!row) {
    return page;
  }
  const spaces::PinnedEntry* folder = spaces::FindEntry(
      row->controller_->active_space().pinned, row->folder_id_);
  if (!folder) {
    return page;
  }
  page.items.push_back(
      {.text = Tr(u"Renommer…"),
       .icon = Icon::kPencil,
       .run = base::BindRepeating(&FolderRow::StartRename, row)});
  page.items.push_back(
      {.text = Tr(u"Couleur du dossier…"),
       .icon = Icon::kFolderFilled,
       .icon_color = row->folder_color_,
       .trailing = u"›",
       .page = base::BindRepeating(&FolderRow::ColorPage, row)});
  if (spaces::DepthOf(row->controller_->active_space().pinned,
                      row->folder_id_) +
          1 <
      spaces::kMaxFolderDepth) {
    page.items.push_back(
        {.text = Tr(u"Nouveau sous-dossier"),
         .icon = Icon::kPlus,
         .run = base::BindRepeating(&SpacesController::NewFolder,
                                    row->controller_->GetWeakPtr(),
                                    row->folder_id_)});
  }
  page.items.push_back(
      {.text = Tr(u"Supprimer le dossier"),
       .icon = Icon::kX,
       .run = base::BindRepeating(&SpacesController::DeleteFolder,
                                  row->controller_->GetWeakPtr(),
                                  row->folder_id_)});
  return page;
}

// static
BroMenu::Page FolderRow::ColorPage(base::WeakPtr<FolderRow> row) {
  BroMenu::Page page{.title = Tr(u"Couleur du dossier")};
  if (!row) {
    return page;
  }
  const spaces::PinnedEntry* folder = spaces::FindEntry(
      row->controller_->active_space().pinned, row->folder_id_);
  if (!folder) {
    return page;
  }
  // "Par défaut", then the first nine Space hues (mockup).
  const bool dark = IsDarkTheme(row.get());
  std::vector<std::optional<int>> hues = {std::nullopt};
  for (size_t i = 0; i < 9; ++i) {
    hues.push_back(spaces::kSpaceHues[i]);
  }
  for (const std::optional<int>& hue : hues) {
    page.cells.push_back(
        {.tooltip = hue ? Tr(u"Couleur") : Tr(u"Par défaut"),
         .dot = hue ? spaces::AccentColor(*hue)
                : dark ? tokens::kTextTertiaryDark
                       : tokens::kTextTertiaryLight,
         .selected = folder->hue == hue,
         .pick = base::BindRepeating(
             [](base::WeakPtr<SpacesController> c, std::string id,
                std::optional<int> hue) {
               if (c) {
                 c->SetFolderHue(id, hue);
               }
             },
             row->controller_->GetWeakPtr(), row->folder_id_, hue)});
  }
  return page;
}

void FolderRow::StartRename() {
  if (rename_field_) {
    return;
  }
  rename_field_ = AddChildView(std::make_unique<InlineRenameField>(
      std::u16string(title_->GetText()), Tr(u"Nom du dossier"),
      spaces::AccentColor(controller_->active_space().hue),
      /*semibold=*/false,
      base::BindOnce(&FolderRow::EndRename, weak_factory_.GetWeakPtr())));
  title_->SetVisible(false);
  InvalidateLayout();
  rename_field_->Begin();
}

void FolderRow::EndRename(std::optional<std::u16string> text) {
  if (!rename_field_) {
    return;
  }
  RemoveChildViewT(rename_field_.ExtractAsDangling());
  title_->SetVisible(!compact_);
  if (text) {
    // May rebuild the list (and delete this row): last thing done here.
    controller_->RenameEntry(folder_id_, base::UTF16ToUTF8(*text));
  }
}

BEGIN_METADATA(FolderRow)
END_METADATA

// InlineRenameField -----------------------------------------------------------

InlineRenameField::InlineRenameField(const std::u16string& text,
                                     const std::u16string& accessible_name,
                                     SkColor accent,
                                     bool semibold,
                                     EndCallback on_end)
    : accent_(accent), on_end_(std::move(on_end)) {
  SetText(text);
  set_controller(this);
  GetViewAccessibility().SetName(accessible_name);
  SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(0, 6)));
  if (semibold) {
    SetFontList(
        gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
  }
  SetBackgroundEnabled(false);
}

InlineRenameField::~InlineRenameField() = default;

void InlineRenameField::Begin() {
  RequestFocus();
  SelectAll(false);
}

void InlineRenameField::OnBlur() {
  views::Textfield::OnBlur();
  End(/*commit=*/true);
}

void InlineRenameField::OnPaintBackground(gfx::Canvas* canvas) {
  const bool dark = IsDarkTheme(this);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  gfx::RectF rect(GetLocalBounds());
  // box-shadow: 0 0 0 2px color-mix(in oklch, var(--accent) 45%, transparent)
  // drawn inside the bounds.
  flags.setColor(SkColorSetA(accent_, 0x73));
  canvas->DrawRoundRect(rect, 5, flags);
  rect.Inset(2);
  flags.setColor(dark ? tokens::kWebZoneDark : tokens::kWebZoneLight);
  canvas->DrawRoundRect(rect, 3, flags);
  flags.setColor(dark ? tokens::kFieldDark : tokens::kFieldLight);
  canvas->DrawRoundRect(rect, 3, flags);
}

void InlineRenameField::OnKeyEvent(ui::KeyEvent* event) {
  views::Textfield::OnKeyEvent(event);
  // Unhandled keys go up to the parents (views::ViewTargeter): Space would
  // press the row or folder button holding the field, and end the rename.
  // The input method types an unhandled character after this: done here
  // for Space, which then stops.
  if (!event->handled() && event->key_code() == ui::VKEY_SPACE &&
      !event->IsCommandDown()) {
    if (event->is_char()) {
      InsertChar(*event);
    }
    event->StopPropagation();
  }
}

bool InlineRenameField::HandleKeyEvent(views::Textfield* sender,
                                       const ui::KeyEvent& key_event) {
  if (key_event.type() != ui::EventType::kKeyPressed) {
    return false;
  }
  if (key_event.key_code() == ui::VKEY_RETURN) {
    End(/*commit=*/true);
    return true;
  }
  if (key_event.key_code() == ui::VKEY_ESCAPE) {
    End(/*commit=*/false);
    return true;
  }
  return false;
}

void InlineRenameField::ContentsChanged(views::Textfield* sender,
                                        const std::u16string& new_contents) {
  if (end_on_text_ &&
      !base::TrimWhitespace(new_contents, base::TRIM_ALL).empty()) {
    End(/*commit=*/true);
  }
}

void InlineRenameField::End(bool commit) {
  if (!on_end_) {
    return;
  }
  std::optional<std::u16string> text;
  if (commit) {
    text = std::u16string(base::TrimWhitespace(GetText(), base::TRIM_ALL));
    if (text->empty()) {
      text.reset();
    }
  }
  // Posted: the field is still handling this key or focus change, and the
  // owner deletes it.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(std::move(on_end_), std::move(text)));
}

BEGIN_METADATA(InlineRenameField)
END_METADATA

}  // namespace bro
