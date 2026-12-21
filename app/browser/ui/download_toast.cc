#include "bro/browser/ui/download_toast.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_strings.h"
#include "cc/paint/paint_flags.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_elider.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"

namespace bro {

namespace {

// The handoff's measures and colors.
constexpr int kPadding = 14;
constexpr int kPaddingBottom = 12;
constexpr int kGap = 12;
constexpr gfx::Size kFile(40, 48);
constexpr int kActionHeight = 30;
constexpr int kBar = 2;
constexpr int kClose = 22;
constexpr base::TimeDelta kShownFor = base::Seconds(6);
constexpr base::TimeDelta kAfterHover = base::Milliseconds(2500);
// The check's pop: 420 ms, 120 ms after the card.
constexpr base::TimeDelta kPopDelay = base::Milliseconds(120);
constexpr base::TimeDelta kPop = base::Milliseconds(420);

constexpr SkColor kBlue = SkColorSetRGB(0x00, 0x57, 0xFF);
constexpr SkColor kBlueHover = SkColorSetRGB(0x00, 0x47, 0xD6);
constexpr SkColor kGreen = SkColorSetRGB(0x33, 0xAC, 0x5A);      // 0.66 0.16 150
constexpr SkColor kGreenText = SkColorSetRGB(0x1C, 0x87, 0x42);  // 0.55 0.14 150

bool IsDark(const views::View* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(
             view->GetColorProvider()->GetColor(ui::kColorWindowBackground));
}

// The popover's material (bro_popover.cc), for the cut-outs around badges.
SkColor Material(bool dark) {
  return dark ? SkColorSetRGB(0x25, 0x27, 0x29) : SkColorSetRGB(0xF9, 0xFA, 0xFC);
}

// A scale for the handoff's pop: 0.4 → 1.15 → 1 (and its opacity, 0 → 1).
float PopScale(float t) {
  if (t >= 1) {
    return 1;
  }
  if (t < 0.6f) {
    return 0.4f + 0.75f * gfx::Tween::CalculateValue(gfx::Tween::EASE_OUT,
                                                     t / 0.6f);
  }
  return 1.15f - 0.15f * gfx::Tween::CalculateValue(gfx::Tween::EASE_IN_OUT,
                                                    (t - 0.6f) / 0.4f);
}

}  // namespace

// "Ouvrir" (blue) and "Afficher dans le Finder" (a field): 30 px, radius 8.
class DownloadToast::ActionButton : public views::Button {
  METADATA_HEADER(ActionButton, views::Button)

 public:
  ActionButton(PressedCallback callback, std::u16string text, bool primary)
      : views::Button(std::move(callback)),
        text_(std::move(text)),
        primary_(primary) {
    GetViewAccessibility().SetName(text_);
    SetInstallFocusRingOnFocus(true);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(gfx::GetStringWidth(text_, Font()) + (primary_ ? 32 : 24),
                     kActionHeight);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    const bool hovered =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    SkColor fill = hovered ? (dark ? tokens::kHoverStrongDark
                                   : tokens::kHoverStrongLight)
                           : (dark ? tokens::kFieldDark : tokens::kFieldLight);
    SkColor text = dark ? tokens::kTextDark : tokens::kTextLight;
    if (primary_) {
      fill = hovered ? kBlueHover : kBlue;
      text = SK_ColorWHITE;
    }
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(fill);
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 8, flags);
    canvas->DrawStringRectWithFlags(
        text_, Font(), text, GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  gfx::FontList Font() const {
    return gfx::FontList().DeriveWithSizeDelta(-1).DeriveWithWeight(
        primary_ ? gfx::Font::Weight::SEMIBOLD : gfx::Font::Weight::MEDIUM);
  }

  const std::u16string text_;
  const bool primary_;
};

BEGIN_METADATA(DownloadToast, ActionButton)
END_METADATA

namespace {

// ×: 22 px, tertiary, the hover's fill.
class CloseButton : public views::Button {
  METADATA_HEADER(CloseButton, views::Button)

 public:
  explicit CloseButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    SetTooltipText(Tr(u"Fermer"));
    GetViewAccessibility().SetName(Tr(u"Fermer"));
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    const bool hovered =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (hovered) {
      flags.setColor(dark ? tokens::kHoverDark : tokens::kHoverLight);
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 6, flags);
    }
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1.4f);
    flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
    flags.setColor(hovered ? (dark ? tokens::kTextDark : tokens::kTextLight)
                           : (dark ? tokens::kTextTertiaryDark
                                   : tokens::kTextTertiaryLight));
    const float x = (width() - 10) / 2.0f, y = (height() - 10) / 2.0f;
    SkPathBuilder cross;
    cross.moveTo(x + 2, y + 2);
    cross.lineTo(x + 8, y + 8);
    cross.moveTo(x + 8, y + 2);
    cross.lineTo(x + 2, y + 8);
    canvas->DrawPath(cross.detach(), flags);
  }
};

BEGIN_METADATA(CloseButton)
END_METADATA

}  // namespace

DownloadToast::DownloadToast(Content content, Callbacks callbacks)
    : content_(std::move(content)),
      callbacks_(std::move(callbacks)),
      shown_(base::TimeTicks::Now()),
      start_(shown_),
      span_(kShownFor) {
  SetNotifyEnterExitOnChild(true);
  primary_ = AddChildView(std::make_unique<ActionButton>(
      base::BindRepeating(
          [](DownloadToast* toast) {
            toast->callbacks_.primary.Run();
            toast->Close(/*by_user=*/true);
          },
          base::Unretained(this)),
      content_.failed ? Tr(u"Réessayer") : Tr(u"Ouvrir"), /*primary=*/true));
  secondary_ = AddChildView(std::make_unique<ActionButton>(
      base::BindRepeating(
          [](DownloadToast* toast) {
            toast->callbacks_.secondary.Run();
            toast->Close(/*by_user=*/true);
          },
          base::Unretained(this)),
      content_.failed ? Tr(u"Afficher les téléchargements")
                      : Tr(u"Afficher dans le Finder"),
      /*primary=*/false));
  close_ = AddChildView(std::make_unique<CloseButton>(base::BindRepeating(
      &DownloadToast::Close, base::Unretained(this), /*by_user=*/true)));

  // A status: screen readers say it without moving there.
  const std::u16string said =
      (content_.failed ? Tr(u"Échec du téléchargement")
                       : Tr(u"Téléchargement terminé")) +
      u", " + content_.name;
  GetViewAccessibility().SetRole(ax::mojom::Role::kStatus);
  GetViewAccessibility().SetName(said);
  GetViewAccessibility().AnnouncePolitely(said);

  tick_.Start(FROM_HERE, base::Milliseconds(16),
              base::BindRepeating(&DownloadToast::Tick,
                                  base::Unretained(this)));
}

DownloadToast::~DownloadToast() = default;

void DownloadToast::Close(bool by_user) {
  if (closed_) {
    return;
  }
  closed_ = true;
  tick_.Stop();
  callbacks_.closed.Run(by_user);
}

gfx::Size DownloadToast::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(kWidth, kPadding + kFile.height() + kGap + kActionHeight +
                               kPaddingBottom + kBar);
}

void DownloadToast::Layout(PassKey) {
  // × in the top right corner, 4 px into the padding.
  close_->SetBounds(width() - kPadding - kClose + 4, kPadding - 4, kClose,
                    kClose);
  const int y = kPadding + kFile.height() + kGap;
  const gfx::Size primary = primary_->GetPreferredSize();
  primary_->SetBounds(kPadding, y, primary.width(), primary.height());
  const gfx::Size secondary = secondary_->GetPreferredSize();
  secondary_->SetBounds(
      primary_->bounds().right() + 6, y,
      std::min(secondary.width(), width() - kPadding - primary_->bounds().right() - 6),
      secondary.height());
}

void DownloadToast::OnPaint(gfx::Canvas* canvas) {
  views::View::OnPaint(canvas);
  const bool dark = IsDark(this);
  const SkColor hair = dark ? tokens::kHairDark : tokens::kHairLight;
  // Within the card's corners (its bar too).
  canvas->ClipPath(SkPath::RRect(SkRRect::MakeRectXY(
                       gfx::RectToSkRect(GetLocalBounds()), kRadius, kRadius)),
                   /*do_anti_alias=*/true);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);

  // The file: a sheet, its corner folded, its extension in its color.
  const gfx::RectF file(kPadding, kPadding, kFile.width(), kFile.height());
  flags.setColor(dark ? SkColorSetRGB(0x2E, 0x30, 0x34)
                      : SkColorSetRGB(0xFE, 0xFD, 0xFC));
  canvas->DrawRoundRect(file, 8, flags);
  {
    gfx::ScopedCanvas scoped(canvas);
    canvas->ClipPath(SkPath::RRect(SkRRect::MakeRectXY(
                         gfx::RectFToSkRect(file), 8, 8)),
                     true);
    flags.setColor(hair);
    SkRRect fold;
    const SkVector radii[4] = {{0, 0}, {0, 0}, {0, 0}, {4, 4}};
    fold.setRectRadii(SkRect::MakeXYWH(file.right() - 11, file.y(), 11, 11),
                      radii);
    canvas->sk_canvas()->drawRRect(fold, flags);
  }
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(1);
  flags.setColor(hair);
  gfx::RectF edge = file;
  edge.Inset(0.5f);
  canvas->DrawRoundRect(edge, 7.5f, flags);
  flags.setStyle(cc::PaintFlags::kFill_Style);
  if (!content_.extension.empty()) {
    canvas->DrawStringRectWithFlags(
        content_.extension,
        gfx::FontList().DeriveWithSizeDelta(-3).DeriveWithWeight(
            gfx::Font::Weight::BOLD),
        content_.file_color,
        gfx::Rect(file.x(), file.y() + 4, file.width(), file.height() - 4),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

  // Its badge, popping in: a green check (a red ! when it failed), cut out
  // of the file by the card's color.
  const float pop_t =
      gfx::Animation::PrefersReducedMotion()
          ? 1
          : std::clamp(static_cast<float>(
                           (base::TimeTicks::Now() - shown_ - kPopDelay) / kPop),
                       0.0f, 1.0f);
  if (pop_t > 0) {
    const float scale = PopScale(pop_t);
    const gfx::PointF center(file.right() + 6 - 10, file.bottom() + 5 - 10);
    gfx::ScopedCanvas scoped(canvas);
    canvas->sk_canvas()->translate(center.x(), center.y());
    canvas->sk_canvas()->scale(scale, scale);
    const uint8_t alpha =
        static_cast<uint8_t>(std::min(1.0f, pop_t / 0.6f) * 255);
    flags.setColor(SkColorSetA(Material(dark), alpha));
    canvas->DrawCircle(gfx::PointF(), 12.5f, flags);
    flags.setColor(
        SkColorSetA(content_.failed ? tokens::kBadge : kGreen, alpha));
    canvas->DrawCircle(gfx::PointF(), 10, flags);
    flags.setColor(SkColorSetA(SK_ColorWHITE, alpha));
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1.7f);
    flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
    flags.setStrokeJoin(cc::PaintFlags::kRound_Join);
    SkPathBuilder sign;
    if (content_.failed) {
      sign.moveTo(0, -4);
      sign.lineTo(0, 1);
      sign.moveTo(0, 4);
      sign.lineTo(0, 4.1f);
    } else {
      // The handoff's M2 5.2l2 2L8 3, about the badge's center.
      sign.moveTo(-3, 0.2f);
      sign.lineTo(-1, 2.2f);
      sign.lineTo(3, -2);
    }
    canvas->DrawPath(sign.detach(), flags);
    flags.setStyle(cc::PaintFlags::kFill_Style);
  }

  // "Téléchargement terminé", the name, "2,4 Mo · Téléchargements".
  const int x = kPadding + kFile.width() + kGap;
  const int right = close_->x() - 4;
  const gfx::FontList small = gfx::FontList().DeriveWithSizeDelta(-2);
  const int flags_text =
      gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING;
  canvas->DrawStringRectWithFlags(
      content_.failed ? Tr(u"Échec du téléchargement")
                      : Tr(u"Téléchargement terminé"),
      small.DeriveWithWeight(gfx::Font::Weight::MEDIUM),
      content_.failed ? tokens::kBadge : kGreenText,
      gfx::Rect(x, kPadding + 1, right - x, 15), flags_text);
  const gfx::FontList name_font =
      gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD);
  canvas->DrawStringRectWithFlags(
      gfx::ElideText(content_.name, name_font, right - x, gfx::ELIDE_MIDDLE),
      name_font, dark ? tokens::kTextDark : tokens::kTextLight,
      gfx::Rect(x, kPadding + 17, right - x, 18), flags_text);
  canvas->DrawStringRectWithFlags(
      content_.meta, small,
      dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight,
      gfx::Rect(x, kPadding + 36, width() - kPadding - x, 15), flags_text);

  // The time left, at the foot (hidden while held).
  if (!held_) {
    const gfx::RectF bar(0, height() - kBar, width(), kBar);
    flags.setColor(hair);
    canvas->DrawRect(bar, flags);
    flags.setColor(kBlue);
    canvas->DrawRect(
        gfx::RectF(bar.x(), bar.y(), bar.width() * Remaining(), kBar), flags);
  }
}

float DownloadToast::Remaining() const {
  if (held_) {
    return from_;
  }
  const float spent =
      static_cast<float>((base::TimeTicks::Now() - start_) / span_);
  return std::clamp(from_ * (1 - spent), 0.0f, 1.0f);
}

void DownloadToast::Tick() {
  SchedulePaint();
  if (!held_ && base::TimeTicks::Now() - start_ >= span_) {
    Close(/*by_user=*/false);
  }
}

void DownloadToast::OnMouseEntered(const ui::MouseEvent& event) {
  if (closed_ || held_) {
    return;
  }
  from_ = Remaining();
  held_ = true;
  SchedulePaint();
}

void DownloadToast::OnMouseExited(const ui::MouseEvent& event) {
  if (closed_ || !held_) {
    return;
  }
  // The rest of the bar, over 2.5 s.
  held_ = false;
  start_ = base::TimeTicks::Now();
  span_ = kAfterHover;
  SchedulePaint();
}

void DownloadToast::OnThemeChanged() {
  views::View::OnThemeChanged();
  SchedulePaint();
}

BEGIN_METADATA(DownloadToast)
END_METADATA

}  // namespace bro
