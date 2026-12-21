#include "bro/browser/ui/update_notice.h"

#include <memory>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_popover.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/prompt_parts.h"
#include "bro/browser/ui/update_checker.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/page_transition_types.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

// The prototype's: Bro's blue, its 18 % halo.
constexpr SkColor kBlue = kBroBlue;
constexpr SkColor kHalo = SkColorSetARGB(0x2E, 0x1E, 0x64, 0xEF);

bool IsDark(const views::View* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(view->GetColorProvider()->GetColor(
             ui::kColorWindowBackground));
}

std::u16string Text(bool up_to_date, bool installs_later) {
  if (up_to_date) {
    return Tr(u"Bro est à jour");
  }
  if (installs_later) {
    return Tr(u"Installation au prochain lancement");
  }
  const std::optional<UpdateChecker::Update>& update =
      UpdateChecker::Get().update();
  return update && update->ready ? Tr(u"Nouvelle version prête")
                                 : Tr(u"Nouvelle version disponible");
}

std::unique_ptr<views::Label> MakeText(std::u16string text,
                                       int size_delta,
                                       gfx::Font::Weight weight,
                                       SkColor color) {
  auto label = std::make_unique<views::Label>(std::move(text));
  label->SetFontList(
      gfx::FontList().DeriveWithSizeDelta(size_delta).DeriveWithWeight(weight));
  label->SetEnabledColor(color);
  label->SetAutoColorReadabilityEnabled(false);
  // The card is drawn by its frame, on a see-through layer.
  label->SetSubpixelRenderingEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetMultiLine(true);
  label->SetLineHeight(17);
  return label;
}

// A note of the window: a 4 px blue dot, then the text.
class NoteRow : public views::View {
  METADATA_HEADER(NoteRow, views::View)

 public:
  NoteRow(std::u16string text, SkColor color) {
    label_ = AddChildView(MakeText(std::move(text), -1,
                                   gfx::Font::Weight::NORMAL, color));
  }
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int width = available_size.width().value_or(272);
    return gfx::Size(width,
                     label_->GetHeightForWidth(std::max(0, width - 12)));
  }
  void Layout(PassKey) override {
    label_->SetBounds(12, 0, std::max(0, width() - 12), height());
  }
  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(kBlue);
    canvas->DrawCircle(gfx::PointF(2, 8.5f), 2, flags);
  }

 private:
  raw_ptr<views::Label> label_ = nullptr;
};

BEGIN_METADATA(NoteRow)
END_METADATA

}  // namespace

UpdateNotice::UpdateNotice(BrowserView* browser_view)
    : views::Button(base::BindRepeating(&UpdateNotice::OnPressed,
                                        base::Unretained(this))),
      browser_view_(browser_view) {
  checker_subscription_ = UpdateChecker::Get().RegisterOnChanged(
      base::BindRepeating(&UpdateNotice::Refresh, base::Unretained(this)));
  manual_check_subscription_ = UpdateChecker::Get().RegisterOnCheckedByHand(
      base::BindRepeating(
          [](UpdateNotice* notice, bool found) {
            if (!found) {
              notice->ShowUpToDate();
            }
          },
          base::Unretained(this)));
  Refresh();
}

UpdateNotice::~UpdateNotice() {
  if (popover_widget_) {
    popover_widget_->RemoveObserver(this);
  }
}

void UpdateNotice::ShowUpToDate() {
  if (!UpdateChecker::Get().update().has_value()) {
    ShowMessage(/*up_to_date=*/true);
  }
}

void UpdateNotice::ShowMessage(bool up_to_date) {
  up_to_date_ = up_to_date;
  installs_later_ = !up_to_date;
  message_timer_.Start(FROM_HERE, base::Seconds(4),
                       base::BindOnce(
                           [](UpdateNotice* notice) {
                             notice->up_to_date_ = false;
                             notice->installs_later_ = false;
                             notice->Refresh();
                           },
                           base::Unretained(this)));
  Refresh();
}

void UpdateNotice::SetCompact(bool compact) {
  if (compact_ != compact) {
    compact_ = compact;
    SchedulePaint();
  }
}

void UpdateNotice::Refresh() {
  const UpdateChecker& checker = UpdateChecker::Get();
  const bool message = up_to_date_ || installs_later_;
  const bool show = message || checker.ShouldNotify();
  const std::u16string text = Text(up_to_date_, installs_later_);
  GetViewAccessibility().SetName(text);
  SetTooltipText(message ? std::u16string() : text + u" · " + Tr(u"Détails"));
  if (GetVisible() != show) {
    SetVisible(show);
    if (parent()) {
      parent()->InvalidateLayout();
    }
  }
  if (!show && popover_widget_) {
    ClosePopoverSoon();
  }
  // Development aid: --bro-update-popover-test opens the window once a
  // newer version is found (with --bro-update-feed).
  if (show && !message && !popover_widget_ &&
      base::CommandLine::ForCurrentProcess()->HasSwitch(
          "bro-update-popover-test")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<UpdateNotice> notice) {
              if (notice && !notice->popover_widget_) {
                notice->ShowPopover();
              }
            },
            weak_factory_.GetWeakPtr()),
        base::Seconds(1));
  }
  SchedulePaint();
}

void UpdateNotice::OnPressed() {
  if (!up_to_date_ && !installs_later_ && UpdateChecker::Get().ShouldNotify()) {
    ShowPopover();
  }
}

void UpdateNotice::ShowPopover() {
  if (popover_widget_) {
    ClosePopoverSoon();
    return;
  }
  if (base::TimeTicks::Now() - popover_closed_ < base::Milliseconds(300)) {
    return;  // This click closed it.
  }
  const UpdateChecker::Update& update = *UpdateChecker::Get().update();
  const bool dark = IsDark(this);
  const SkColor text = dark ? tokens::kTextDark : tokens::kTextLight;
  const SkColor secondary =
      dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;

  // The prototype's window: 300 px, 14 px padding, 12 px between blocks.
  auto contents = std::make_unique<views::View>();
  contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(), 12));

  auto* header = contents->AddChildView(std::make_unique<views::View>());
  header->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 12,
      /*collapse_margins_spacing=*/false));
  static_cast<views::BoxLayout*>(header->GetLayoutManager())
      ->set_cross_axis_alignment(views::BoxLayout::CrossAxisAlignment::kCenter);
  header->AddChildView(std::make_unique<PromptGlyph>());
  auto* titles = header->AddChildView(std::make_unique<views::View>());
  titles->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(), 2));
  const std::u16string label = base::UTF8ToUTF16(update.label);
  titles->AddChildView(MakeText(update.ready
                                    ? Tr(u"Bro $1 est prêt", {label})
                                    : Tr(u"Bro $1 est disponible", {label}),
                                0, gfx::Font::Weight::SEMIBOLD, text));
  std::u16string sub = Tr(u"Nouvelle version de Bro");
  if (update.ready) {
    sub = Tr(u"Téléchargé, s'installe au prochain lancement");
  } else if (update.size > 0) {
    sub = Tr(u"Téléchargement · $1 Mo",
             {base::NumberToString16((update.size + 512 * 1024) /
                                     (1024 * 1024))});
  }
  titles->AddChildView(
      MakeText(std::move(sub), -1, gfx::Font::Weight::NORMAL, secondary));

  if (!update.notes.empty()) {
    auto* notes = contents->AddChildView(std::make_unique<views::View>());
    notes->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 6));
    for (const std::string& note : update.notes) {
      notes->AddChildView(
          std::make_unique<NoteRow>(base::UTF8ToUTF16(note), text));
    }
  }
  contents->AddChildView(
      MakeText(Tr(u"Vos onglets, Spaces et splits sont restaurés au redémarrage."),
               -1, gfx::Font::Weight::NORMAL, secondary));

  auto* buttons = contents->AddChildView(std::make_unique<views::View>());
  buttons->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));
  if (update.ready) {
    buttons->AddChildView(std::make_unique<PromptButton>(
        Tr(u"Redémarrer maintenant"), /*primary=*/true,
        base::BindRepeating(&UpdateNotice::Restart, base::Unretained(this))));
  } else {
    buttons->AddChildView(std::make_unique<PromptButton>(
        Tr(u"Télécharger"), /*primary=*/true,
        base::BindRepeating(&UpdateNotice::Download, base::Unretained(this))));
  }
  buttons->AddChildView(std::make_unique<PromptButton>(
      Tr(u"Plus tard"), /*primary=*/false,
      base::BindRepeating(&UpdateNotice::Later, base::Unretained(this))));

  // The prototype's window: 300 px (padding included), 14 px padding, 6 px
  // above the card, its left edge on the card's.
  auto frame =
      std::make_unique<PopoverFrame>(std::move(contents), 14, gfx::Insets(14));
  const gfx::Size size = frame->CardSize(300);
  const gfx::Rect card = GetBoundsInScreen();
  popover_widget_ = ::bro::ShowPopover(
      GetWidget(), std::move(frame),
      gfx::Rect(card.x(), card.y() - 6 - size.height(), size.width(),
                size.height()),
      /*activatable=*/true, "BroUpdatePopover");
  popover_widget_->AddObserver(this);
}

void UpdateNotice::OnWidgetActivationChanged(views::Widget* widget,
                                             bool active) {
  if (!active && widget == popover_widget_.get()) {
    ClosePopoverSoon();
  }
}

void UpdateNotice::OnWidgetDestroying(views::Widget* widget) {
  widget->RemoveObserver(this);
}

void UpdateNotice::ClosePopoverSoon() {
  popover_closed_ = base::TimeTicks::Now();
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<UpdateNotice> notice) {
                       if (notice && notice->popover_widget_) {
                         notice->popover_widget_->RemoveObserver(
                             notice.get());
                         motion::FadeOut(std::move(notice->popover_widget_));
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

void UpdateNotice::Download() {
  if (const std::optional<UpdateChecker::Update>& update =
          UpdateChecker::Get().update()) {
    chrome::AddSelectedTabWithURL(browser_view_->browser(), update->page,
                                  ui::PAGE_TRANSITION_LINK);
  }
  ClosePopoverSoon();
}

void UpdateNotice::Restart() {
  ClosePopoverSoon();
  UpdateChecker::Get().InstallNow();
}

void UpdateNotice::Later() {
  ClosePopoverSoon();
  const std::optional<UpdateChecker::Update>& update =
      UpdateChecker::Get().update();
  const bool ready = update && update->ready;
  UpdateChecker::Get().Dismiss();
  if (ready) {
    ShowMessage(/*up_to_date=*/false);
  }
}

gfx::Size UpdateNotice::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return compact_ ? gfx::Size(kCompactWidth, kCompactHeight)
                  : gfx::Size(available_size.width().value_or(0), kHeight);
}

void UpdateNotice::PaintButtonContents(gfx::Canvas* canvas) {
  const bool dark = IsDark(this);
  const bool hovered =
      GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  if (compact_) {
    // The icon and the dot.
    if (hovered) {
      flags.setColor(dark ? tokens::kHoverDark : tokens::kHoverLight);
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 7, flags);
    }
    const gfx::PointF c = gfx::RectF(GetLocalBounds()).CenterPoint();
    PaintIcon(canvas, up_to_date_ ? Icon::kCheck : Icon::kUpdate,
              gfx::RectF(c.x() - 7.5f, c.y() - 7.5f, 15, 15), kBlue);
    if (!up_to_date_ && !installs_later_) {
      flags.setColor(kBlue);
      canvas->DrawCircle(gfx::PointF(width() - 6 - 3, 4 + 3), 3, flags);
    }
    return;
  }

  // The card: 34 px, radius 9, the page's color, a 1 px hairline inside;
  // a touch darker under the mouse.
  const gfx::RectF card(GetLocalBounds());
  SkColor fill = dark ? tokens::kWebZoneDark : tokens::kWebZoneLight;
  if (hovered) {
    fill = color_utils::AlphaBlend(SK_ColorBLACK, fill, 0.03f);
  }
  flags.setColor(fill);
  canvas->DrawRoundRect(card, 9, flags);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(1);
  flags.setColor(dark ? tokens::kHairDark : tokens::kHairLight);
  gfx::RectF ring = card;
  ring.Inset(0.5f);
  canvas->DrawRoundRect(ring, 8.5f, flags);
  flags.setStyle(cc::PaintFlags::kFill_Style);

  // padding 0 10px 0 9px: icon (16 px), 9 px, text, 9 px, dot (7 px).
  const float cy = card.CenterPoint().y();
  PaintIcon(canvas, up_to_date_ ? Icon::kCheck : Icon::kUpdate,
            gfx::RectF(card.x() + 9 + 0.5f, cy - 7.5f, 15, 15), kBlue);
  const int text_x = static_cast<int>(card.x()) + 9 + 16 + 9;
  int text_right = static_cast<int>(card.right()) - 10;
  if (!up_to_date_ && !installs_later_) {
    const gfx::PointF dot(card.right() - 10 - 3.5f, cy);
    flags.setColor(kHalo);
    canvas->DrawCircle(dot, 6.5f, flags);
    flags.setColor(kBlue);
    canvas->DrawCircle(dot, 3.5f, flags);
    text_right -= 7 + 9;
  }
  canvas->DrawStringRectWithFlags(
      Text(up_to_date_, installs_later_),
      gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM),
      dark ? tokens::kTextDark : tokens::kTextLight,
      gfx::Rect(text_x, static_cast<int>(card.y()),
                std::max(0, text_right - text_x), 34),
      gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

BEGIN_METADATA(UpdateNotice)
END_METADATA

}  // namespace bro
