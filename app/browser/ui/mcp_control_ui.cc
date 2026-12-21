#include "bro/browser/ui/mcp_control_ui.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_popover.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/prompt_parts.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/label.h"

namespace bro::mcp {

namespace {

// The default browser card's measures, a little wider.
constexpr int kWidth = 372;
constexpr int kMargin = 20;  // From the window's edges.
constexpr int kPadding = 14;
constexpr int kTextX = kPadding + 36 + 12;
constexpr int kTextWidth = kWidth - kPadding - kTextX;

// A click meant for the page, as the card comes under the pointer, isn't an
// answer.
constexpr base::TimeDelta kTooSoon = base::Milliseconds(600);

views::Widget* WidgetOf(BrowserWindowInterface* window) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(window);
  return browser_view ? browser_view->GetWidget() : nullptr;
}

bool IsDark(const views::View* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(view->GetColorProvider()->GetColor(
             ui::kColorWindowBackground));
}

std::unique_ptr<views::Label> MakeText(std::u16string text,
                                       int size_delta,
                                       gfx::Font::Weight weight,
                                       int line_height) {
  auto label = std::make_unique<views::Label>(std::move(text));
  label->SetFontList(
      gfx::FontList().DeriveWithSizeDelta(size_delta).DeriveWithWeight(weight));
  label->SetAutoColorReadabilityEnabled(false);
  label->SetSubpixelRenderingEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetMultiLine(true);
  label->SetLineHeight(line_height);
  return label;
}

// The question.
class ConsentView : public views::View {
  METADATA_HEADER(ConsentView, views::View)

 public:
  ConsentView(const std::u16string& client,
              base::OnceCallback<void(bool)> answer)
      : answer_(std::move(answer)), shown_(base::TimeTicks::Now()) {
    const std::u16string title =
        Tr(u"Laisser $1 agir dans vos pages ?", {client});
    GetViewAccessibility().SetRole(ax::mojom::Role::kAlertDialog);
    GetViewAccessibility().SetName(title);
    glyph_ = AddChildView(std::make_unique<PromptGlyph>());
    title_ =
        AddChildView(MakeText(title, 0, gfx::Font::Weight::SEMIBOLD, 16));
    sub_ = AddChildView(MakeText(
        Tr(u"Il pourra cliquer, écrire et changer de page dans vos onglets, "
           u"comme vous. Les mots de passe, les codes reçus et les cartes "
           u"bancaires lui restent cachés. Vous pourrez l’arrêter à tout "
           u"moment."),
        -1, gfx::Font::Weight::NORMAL, 17));
    allow_ = AddChildView(std::make_unique<PromptButton>(
        Tr(u"Autoriser pour cette session"), /*primary=*/true,
        base::BindRepeating(&ConsentView::OnPressed, base::Unretained(this),
                            true)));
    refuse_ = AddChildView(std::make_unique<PromptButton>(
        Tr(u"Refuser"), /*primary=*/false,
        base::BindRepeating(&ConsentView::OnPressed, base::Unretained(this),
                            false)));
  }

  // views::View:
  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    const bool dark = IsDark(this);
    title_->SetEnabledColor(dark ? tokens::kTextDark : tokens::kTextLight);
    sub_->SetEnabledColor(dark ? tokens::kTextSecondaryDark
                               : tokens::kTextSecondaryLight);
  }
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(kWidth, Arrange(/*apply=*/false));
  }
  void Layout(PassKey) override { Arrange(/*apply=*/true); }

 private:
  void OnPressed(bool allowed, const ui::Event& event) {
    if (allowed && (!(event.IsMouseEvent() || event.IsGestureEvent()) ||
                    base::TimeTicks::Now() - shown_ < kTooSoon)) {
      return;
    }
    if (answer_) {
      // Posted: the answer closes the card.
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(std::move(answer_), allowed));
    }
  }

  // As the default browser card. Returns the height.
  int Arrange(bool apply) const {
    const int title_height = title_->GetHeightForWidth(kTextWidth);
    const int sub_height = sub_->GetHeightForWidth(kTextWidth);
    const int buttons_y =
        kPadding + std::max(36, title_height + 3 + sub_height) + 12;
    if (apply) {
      glyph_->SetBounds(kPadding, kPadding, 36, 36);
      title_->SetBounds(kTextX, kPadding, kTextWidth, title_height);
      sub_->SetBounds(kTextX, kPadding + title_height + 3, kTextWidth,
                      sub_height);
      allow_->SetBounds(kTextX, buttons_y, allow_->GetPreferredSize().width(),
                        30);
      refuse_->SetBounds(allow_->bounds().right() + 8, buttons_y,
                         refuse_->GetPreferredSize().width(), 30);
    }
    return buttons_y + 30 + kPadding;
  }

  base::OnceCallback<void(bool)> answer_;
  const base::TimeTicks shown_;
  raw_ptr<views::View> glyph_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> sub_ = nullptr;
  raw_ptr<views::Button> allow_ = nullptr;
  raw_ptr<views::Button> refuse_ = nullptr;
};

BEGIN_METADATA(ConsentView)
END_METADATA

gfx::FontList SignFont() {
  return gfx::FontList().DeriveWithSizeDelta(-1).DeriveWithWeight(
      gfx::Font::Weight::MEDIUM);
}

// "Arrêter", on the dark pill.
class StopButton : public views::Button {
  METADATA_HEADER(StopButton, views::Button)

 public:
  explicit StopButton(PressedCallback callback)
      : views::Button(std::move(callback)), text_(Tr(u"Arrêter")) {
    GetViewAccessibility().SetName(text_);
    SetPreferredSize(
        gfx::Size(gfx::Canvas::GetStringWidth(text_, SignFont()) + 24, 26));
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool hovered =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetA(SK_ColorWHITE, hovered ? 0x47 : 0x2E));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 13, flags);
    canvas->DrawStringRectWithFlags(
        text_, SignFont(), SK_ColorWHITE, GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  const std::u16string text_;
};

BEGIN_METADATA(StopButton)
END_METADATA

// The sign: two sparkles, "Claude agit dans Bro", "Arrêter".
class SignView : public views::View {
  METADATA_HEADER(SignView, views::View)

 public:
  SignView(const std::u16string& client, base::RepeatingClosure stop)
      : text_(Tr(u"$1 agit dans Bro", {client})) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kAlert);
    GetViewAccessibility().SetName(text_);
    stop_ = AddChildView(std::make_unique<StopButton>(base::BindRepeating(
        [](const base::RepeatingClosure& stop, const ui::Event&) {
          // Posted: it closes the sign.
          base::SequencedTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
                                                                   stop);
        },
        std::move(stop))));
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(kSignTextX + TextWidth() + 12 +
                         stop_->GetPreferredSize().width() + 5,
                     36);
  }
  void Layout(PassKey) override {
    const int stop_width = stop_->GetPreferredSize().width();
    stop_->SetBounds(width() - 5 - stop_width, 5, stop_width, 26);
  }
  void OnPaint(gfx::Canvas* canvas) override {
    PaintIcon(canvas, Icon::kSparkle, gfx::RectF(12, 10, 16, 16),
              SK_ColorWHITE);
    canvas->DrawStringRectWithFlags(
        text_, SignFont(), SK_ColorWHITE,
        gfx::Rect(kSignTextX, 0, TextWidth(), height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  static constexpr int kSignTextX = 12 + 16 + 8;

  int TextWidth() const {
    return gfx::Canvas::GetStringWidth(text_, SignFont()) + 1;
  }

  const std::u16string text_;
  raw_ptr<views::Button> stop_ = nullptr;
};

BEGIN_METADATA(SignView)
END_METADATA

}  // namespace

// MARK: WindowNote.

WindowNote::WindowNote(views::Widget* parent) : parent_(parent) {
  observation_.Observe(parent);
}

WindowNote::~WindowNote() {
  frame_ = nullptr;
  motion::FadeOut(std::move(widget_));
}

bool WindowNote::IsOn(BrowserWindowInterface* window) const {
  return parent_ && parent_ == WidgetOf(window);
}

void WindowNote::ShowFrame(std::unique_ptr<PopoverFrame> frame,
                           const char* name) {
  frame_ = frame.get();
  const gfx::Rect card =
      Place(parent_->GetWindowBoundsInScreen(), frame_->CardSize());
  widget_ = ShowPopover(parent_, std::move(frame), card,
                        /*activatable=*/false, name);
}

void WindowNote::OnWidgetBoundsChanged(views::Widget* widget,
                                       const gfx::Rect& new_bounds) {
  if (widget_ && frame_) {
    widget_->SetBounds(PopoverWindowBounds(
        Place(parent_->GetWindowBoundsInScreen(), frame_->CardSize())));
  }
}

void WindowNote::OnWidgetDestroying(views::Widget* widget) {
  observation_.Reset();
  frame_ = nullptr;
  if (widget_) {
    widget_->CloseNow();
    widget_.reset();
  }
  parent_ = nullptr;
}

// MARK: The question and the sign.

ConsentCard::ConsentCard(views::Widget* parent) : WindowNote(parent) {}
ControlSign::ControlSign(views::Widget* parent) : WindowNote(parent) {}

// static
std::unique_ptr<ConsentCard> ConsentCard::Show(
    BrowserWindowInterface* window,
    const std::u16string& client,
    base::OnceCallback<void(bool allowed)> answer) {
  views::Widget* parent = WidgetOf(window);
  if (!parent) {
    return nullptr;
  }
  auto card = std::unique_ptr<ConsentCard>(new ConsentCard(parent));
  card->ShowFrame(
      std::make_unique<PopoverFrame>(
          std::make_unique<ConsentView>(client, std::move(answer)), 14,
          gfx::Insets()),
      "BroAssistantConsent");
  CallUserAttention();
  return card;
}

gfx::Rect ConsentCard::Place(const gfx::Rect& window,
                             const gfx::Size& size) const {
  return gfx::Rect(window.right() - kMargin - size.width(),
                   window.bottom() - kMargin - size.height(), size.width(),
                   size.height());
}

// static
std::unique_ptr<ControlSign> ControlSign::Show(BrowserWindowInterface* window,
                                               const std::u16string& client,
                                               base::RepeatingClosure stop) {
  views::Widget* parent = WidgetOf(window);
  if (!parent) {
    return nullptr;
  }
  auto sign = std::unique_ptr<ControlSign>(new ControlSign(parent));
  sign->ShowFrame(std::make_unique<PopoverFrame>(
                      std::make_unique<SignView>(client, std::move(stop)), 18,
                      gfx::Insets(),
                      PopoverFrame::Pill{SkColorSetRGB(0x19, 0x1B, 0x1D)}),
                  "BroAssistantSign");
  return sign;
}

gfx::Rect ControlSign::Place(const gfx::Rect& window,
                             const gfx::Size& size) const {
  return gfx::Rect(window.x() + (window.width() - size.width()) / 2,
                   window.bottom() - kMargin - size.height(), size.width(),
                   size.height());
}

}  // namespace bro::mcp
