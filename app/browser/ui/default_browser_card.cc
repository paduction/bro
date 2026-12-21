#include "bro/browser/ui/default_browser_card.h"

#include <utility>

#include "base/memory/scoped_refptr.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_popover.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/prompt_parts.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/shell_integration.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/label.h"

namespace bro {

namespace {

// 300 px of content (the prototype's width without box-sizing) and the
// padding.
constexpr int kWidth = 300 + 2 * 14;
constexpr int kMargin = 20;   // From the window's right and bottom edges.
constexpr int kPadding = 14;
constexpr int kTextX = kPadding + 36 + 12;

std::unique_ptr<DefaultBrowserCard>& Current() {
  static base::NoDestructor<std::unique_ptr<DefaultBrowserCard>> card;
  return *card;
}

bool IsDark(const views::View* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(view->GetColorProvider()->GetColor(
             ui::kColorWindowBackground));
}

std::unique_ptr<views::Label> MakeText(std::u16string text,
                                       int size_delta,
                                       gfx::Font::Weight weight) {
  auto label = std::make_unique<views::Label>(std::move(text));
  label->SetFontList(
      gfx::FontList().DeriveWithSizeDelta(size_delta).DeriveWithWeight(weight));
  label->SetAutoColorReadabilityEnabled(false);
  label->SetSubpixelRenderingEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetMultiLine(true);
  return label;
}

// The card's ×: 22 px, tertiary, hover background.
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
    const gfx::RectF bounds(GetLocalBounds());
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(dark ? tokens::kHoverDark : tokens::kHoverLight);
      canvas->DrawRoundRect(bounds, 6, flags);
    }
    const gfx::PointF c = bounds.CenterPoint();
    PaintIcon(canvas, Icon::kX, gfx::RectF(c.x() - 7, c.y() - 7, 14, 14),
              dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight);
  }
};

BEGIN_METADATA(CloseButton)
END_METADATA

}  // namespace

namespace {

// What each card says.
struct Words {
  std::u16string title;
  std::u16string text;
  std::u16string accept;
  std::u16string decline;
};

Words WordsFor(DefaultBrowserCard::Kind kind) {
  switch (kind) {
    case DefaultBrowserCard::Kind::kBrowser:
      return {Tr(u"Bro n’est pas votre navigateur par défaut"),
              Tr(u"Les liens de vos apps s’ouvrent encore ailleurs."),
              Tr(u"Définir par défaut"), Tr(u"Plus tard")};
    case DefaultBrowserCard::Kind::kPdf:
      return {Tr(u"Ouvrir vos PDF avec Bro ?"),
              Tr(u"Vos PDF s’ouvrent encore dans une autre app."),
              Tr(u"Définir par défaut"), Tr(u"Plus tard")};
    case DefaultBrowserCard::Kind::kCookies:
      return {Tr(u"Accepter les cookies automatiquement ?"),
              Tr(u"Ce site ne permet pas de les refuser. Bro peut cliquer "
                 u"« Accepter » pour vous sur ce genre de bandeau. Vous "
                 u"pourrez changer d’avis dans les Réglages."),
              Tr(u"Oui, accepter"), Tr(u"Non merci")};
    case DefaultBrowserCard::Kind::kWebKit:
      return {Tr(u"Ouvrir avec le moteur de Safari ?"),
              Tr(u"Cette page semble protégée : elle ne se lit pas "
                 u"autrement dans Bro. Il faudra peut-être vous y "
                 u"reconnecter."),
              Tr(u"Ouvrir"), Tr(u"Non merci")};
    case DefaultBrowserCard::Kind::kHeavyPage:
      return {Tr(u"Une page prend beaucoup de mémoire"), u"",
              Tr(u"Recharger la page"), Tr(u"Plus tard")};
    case DefaultBrowserCard::Kind::kBusyPage:
      return {Tr(u"Une page travaille beaucoup en arrière-plan"), u"",
              Tr(u"Mettre en sommeil"), Tr(u"Plus tard")};
  }
}

}  // namespace

// The card's contents (its material and shadow: PopoverFrame, radius 14).
class DefaultBrowserCard::CardView : public views::View {
  METADATA_HEADER(CardView, views::View)

 public:
  CardView(Kind kind,
           const std::u16string& text,
           base::RepeatingClosure set_default,
           base::RepeatingClosure later) {
    const Words words = WordsFor(kind);
    glyph_ = AddChildView(std::make_unique<PromptGlyph>());
    title_ =
        AddChildView(MakeText(words.title, 0, gfx::Font::Weight::SEMIBOLD));
    sub_ = AddChildView(MakeText(text.empty() ? words.text : text, -1,
                                 gfx::Font::Weight::NORMAL));
    title_->SetLineHeight(16);
    sub_->SetLineHeight(17);
    close_ = AddChildView(std::make_unique<CloseButton>(
        views::Button::PressedCallback(later)));
    set_default_ = AddChildView(std::make_unique<PromptButton>(
        words.accept, /*primary=*/true,
        views::Button::PressedCallback(set_default)));
    later_ = AddChildView(std::make_unique<PromptButton>(
        words.decline, /*primary=*/false,
        views::Button::PressedCallback(later)));
  }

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
  // padding 14: glyph (36), 12, title and text (3 apart), × (22, 4 px into
  // the corner); 12 below, the buttons, 48 px in, 8 apart. Returns the
  // height.
  int Arrange(bool apply) const {
    const int close_x = kWidth - kPadding - 22 + 4;
    const int text_width = close_x - 12 - kTextX;
    const int title_height = title_->GetHeightForWidth(text_width);
    const int sub_height = sub_->GetHeightForWidth(text_width);
    const int header =
        std::max(36, title_height + 3 + sub_height);
    const int buttons_y = kPadding + header + 12;
    if (apply) {
      glyph_->SetBounds(kPadding, kPadding, 36, 36);
      title_->SetBounds(kTextX, kPadding, text_width, title_height);
      sub_->SetBounds(kTextX, kPadding + title_height + 3, text_width,
                      sub_height);
      close_->SetBounds(close_x, kPadding - 4, 22, 22);
      const gfx::Size primary = set_default_->GetPreferredSize();
      set_default_->SetBounds(kTextX, buttons_y, primary.width(), 30);
      later_->SetBounds(set_default_->bounds().right() + 8, buttons_y,
                        later_->GetPreferredSize().width(), 30);
    }
    return buttons_y + 30 + kPadding;
  }

  raw_ptr<views::View> glyph_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> sub_ = nullptr;
  raw_ptr<views::Button> close_ = nullptr;
  raw_ptr<views::Button> set_default_ = nullptr;
  raw_ptr<views::Button> later_ = nullptr;
};

BEGIN_METADATA(DefaultBrowserCard, CardView)
END_METADATA

// "Bro est votre navigateur par défaut": in a dark pill (PopoverFrame), 36 px,
// a green check.
class DefaultBrowserCard::DoneView : public views::View {
  METADATA_HEADER(DoneView, views::View)

 public:
  explicit DoneView(Kind kind) : kind_(kind) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kAlert);
    GetViewAccessibility().SetName(Text());
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    // padding 0 14px 0 10px: check (18), 8, text.
    return gfx::Size(10 + 18 + 8 + gfx::Canvas::GetStringWidth(Text(), Font()) +
                         14,
                     36);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetRGB(0x45, 0xB1, 0x64));
    canvas->DrawCircle(gfx::PointF(10 + 9, 18), 9, flags);
    PaintIcon(canvas, Icon::kCheck, gfx::RectF(10 + 4, 18 - 5, 10, 10),
              SK_ColorWHITE);
    canvas->DrawStringRectWithFlags(
        Text(), Font(), SK_ColorWHITE,
        gfx::Rect(10 + 18 + 8, 0, width() - 36 - 14, height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  std::u16string Text() const {
    switch (kind_) {
      case Kind::kPdf:
        return Tr(u"Bro ouvre maintenant vos PDF");
      case Kind::kCookies:
        return Tr(u"Bro accepte les cookies pour vous");
      case Kind::kWebKit:  // Not shown, nor the two below.
      case Kind::kHeavyPage:
      case Kind::kBusyPage:
      case Kind::kBrowser:
        return Tr(u"Bro est votre navigateur par défaut");
    }
  }
  static gfx::FontList Font() {
    return gfx::FontList().DeriveWithSizeDelta(-1).DeriveWithWeight(
        gfx::Font::Weight::MEDIUM);
  }

  const Kind kind_;
};

BEGIN_METADATA(DefaultBrowserCard, DoneView)
END_METADATA

// static
void DefaultBrowserCard::Show(BrowserWindowInterface* window,
                              base::OnceClosure declined,
                              Kind kind,
                              base::OnceClosure accepted,
                              const std::u16string& text) {
  BrowserView* browser_view =
      BrowserView::GetBrowserViewForBrowser(window);
  if (!browser_view || !browser_view->GetWidget()) {
    return;
  }
  Current().reset(new DefaultBrowserCard(browser_view->GetWidget(),
                                         std::move(declined), kind,
                                         std::move(accepted)));
  Current()->SetContents(std::make_unique<PopoverFrame>(
      std::make_unique<CardView>(
          kind, text,
          base::BindRepeating(&DefaultBrowserCard::SetAsDefault,
                              Current()->weak_factory_.GetWeakPtr()),
          base::BindRepeating(&DefaultBrowserCard::Decline,
                              Current()->weak_factory_.GetWeakPtr())),
      14, gfx::Insets()));
}

// static
bool DefaultBrowserCard::IsShowing() {
  return !!Current();
}

// static
void DefaultBrowserCard::Dismiss(Kind kind) {
  if (Current() && Current()->kind_ == kind) {
    Current()->Close();
  }
}

// static
void DefaultBrowserCard::ShowDoneForTest(BrowserWindowInterface* window) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(window);
  if (!browser_view || !browser_view->GetWidget()) {
    return;
  }
  Current().reset(new DefaultBrowserCard(
      browser_view->GetWidget(), base::OnceClosure(), Kind::kBrowser,
      base::OnceClosure()));
  Current()->ShowDone();
}

DefaultBrowserCard::DefaultBrowserCard(views::Widget* parent,
                                       base::OnceClosure declined,
                                       Kind kind,
                                       base::OnceClosure accepted)
    : parent_(parent),
      declined_(std::move(declined)),
      accepted_(std::move(accepted)),
      kind_(kind) {
  observation_.Observe(parent);
}

DefaultBrowserCard::~DefaultBrowserCard() {
  if (widget_) {
    motion::FadeOut(std::move(widget_));
  }
}

void DefaultBrowserCard::SetContents(std::unique_ptr<PopoverFrame> frame) {
  if (widget_) {
    motion::FadeOut(std::move(widget_));
  }
  frame_ = frame.get();
  widget_ = ShowPopover(parent_, std::move(frame), CardBounds(frame_),
                        /*activatable=*/false, "BroDefaultBrowserCard");
}

gfx::Rect DefaultBrowserCard::CardBounds(PopoverFrame* frame) const {
  const gfx::Size size = frame->CardSize();
  const gfx::Rect window = parent_->GetWindowBoundsInScreen();
  return gfx::Rect(window.right() - kMargin - size.width(),
                   window.bottom() - kMargin - size.height(), size.width(),
                   size.height());
}

void DefaultBrowserCard::Reposition() {
  if (widget_ && frame_) {
    widget_->SetBounds(PopoverWindowBounds(CardBounds(frame_)));
  }
}

void DefaultBrowserCard::OnWidgetBoundsChanged(views::Widget* widget,
                                               const gfx::Rect& new_bounds) {
  Reposition();
}

void DefaultBrowserCard::OnWidgetDestroying(views::Widget* widget) {
  observation_.Reset();
  Close();
}

void DefaultBrowserCard::SetAsDefault() {
  // macOS asks the user to confirm; the card waits for the outcome.
  if (widget_) {
    widget_->Hide();
  }
  if (kind_ == Kind::kCookies || kind_ == Kind::kHeavyPage ||
      kind_ == Kind::kBusyPage) {
    if (accepted_) {
      std::move(accepted_).Run();
    }
    if (kind_ == Kind::kCookies) {
      ShowDone();
    } else {
      Close();
    }
    return;
  }
  if (kind_ == Kind::kWebKit) {
    Close();
    if (accepted_) {
      std::move(accepted_).Run();
    }
    return;
  }
  if (kind_ == Kind::kPdf) {
    // PDFs (the "com.adobe.pdf" type): Launch Services, without asking.
    if (shell_integration::SetAsDefaultHandlerForUTType("com.adobe.pdf")) {
      ShowDone();
    } else {
      Close();
    }
    return;
  }
  base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
      ->StartSetAsDefault(base::BindOnce(
          [](base::WeakPtr<DefaultBrowserCard> card,
             shell_integration::DefaultWebClientState state) {
            if (!card) {
              return;
            }
            if (state == shell_integration::IS_DEFAULT) {
              card->ShowDone();
            } else {
              card->Close();
            }
          },
          weak_factory_.GetWeakPtr()));
}

void DefaultBrowserCard::Decline() {
  if (declined_) {
    std::move(declined_).Run();
  }
  Close();
}

void DefaultBrowserCard::ShowDone() {
  SetContents(std::make_unique<PopoverFrame>(
      std::make_unique<DoneView>(kind_), 18, gfx::Insets(),
      PopoverFrame::Pill{SkColorSetRGB(0x19, 0x1B, 0x1D)}));
  done_timer_.Start(FROM_HERE, base::Milliseconds(2200),
                    base::BindOnce(&DefaultBrowserCard::Close,
                                   weak_factory_.GetWeakPtr()));
}

void DefaultBrowserCard::Close() {
  if (widget_) {
    widget_->Hide();
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](DefaultBrowserCard* card) {
                       if (Current().get() == card) {
                         Current().reset();
                       }
                     },
                     base::Unretained(this)));
}

}  // namespace bro
