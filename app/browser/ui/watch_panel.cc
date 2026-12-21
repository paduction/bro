#include "bro/browser/ui/watch_panel.h"

#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "bro/browser/ai/page_watch.h"
#include "bro/browser/spaces/link_rules.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/page_watcher.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/spaces_controller.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/font_list.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace bro {

namespace {

constexpr int kCardWidth = 340;
constexpr int kMargin = 16;

struct Shown {
  std::unique_ptr<views::BubbleDialogDelegate> delegate;
  std::unique_ptr<views::Widget> widget;
};

Shown& Current() {
  static base::NoDestructor<Shown> shown;
  return *shown;
}

void CloseCurrent() {
  if (Current().widget) {
    Current().widget->Close();
  }
}

class WatchCard : public views::BoxLayoutView,
                  public views::TextfieldController {
  METADATA_HEADER(WatchCard, views::BoxLayoutView)

 public:
  WatchCard(Profile* profile,
            const GURL& url,
            const std::u16string& title,
            bool dark,
            SkColor accent)
      : profile_(profile->GetWeakPtr()),
        url_(url),
        page_title_(title),
        dark_(dark),
        accent_(accent) {
    SetOrientation(views::BoxLayout::Orientation::kVertical);
    SetBetweenChildSpacing(10);
    SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
    AddLabel(Tr(u"Me prévenir si la page change"),
             gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD),
             dark ? tokens::kTextDark : tokens::kTextLight);
    text_ = AddLabel(
        Tr(u"Bro lira cette page de temps en temps, comme un visiteur sans "
           u"compte, et vous préviendra."),
        gfx::FontList().DeriveWithSizeDelta(-1), Secondary());

    // Its background is its frame's: without its own, a Textfield has none.
    auto* frame = AddChildView(std::make_unique<views::View>());
    frame->SetUseDefaultFillLayout(true);
    frame->SetBackground(views::CreateRoundedRectBackground(Field(), 8.0f));
    field_ = frame->AddChildView(std::make_unique<views::Textfield>());
    field_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(7, 10)));
    field_->SetBackgroundEnabled(false);
    field_->SetPlaceholderText(Tr(u"Le prix, la disponibilité…"));
    field_->GetViewAccessibility().SetName(Tr(u"Ce qui vous intéresse"));
    field_->set_controller(this);
    AddLabel(Tr(u"Laissez vide pour toute la page."),
             gfx::FontList().DeriveWithSizeDelta(-2),
             dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight);

    choices_ = AddChildView(std::make_unique<views::BoxLayoutView>());
    choices_->SetBetweenChildSpacing(6);
    for (int hours : ai::kWatchEveryChoices) {
      choices_->AddChildView(
          MakeButton(WatchEveryLabel(hours),
                     base::BindRepeating(&WatchCard::Choose,
                                         base::Unretained(this), hours)));
    }
    Choose(every_hours_);

    auto* footer = AddChildView(std::make_unique<views::BoxLayoutView>());
    footer->SetBetweenChildSpacing(8);
    footer->SetMainAxisAlignment(views::BoxLayout::MainAxisAlignment::kEnd);
    cancel_ = footer->AddChildView(
        MakeButton(Tr(u"Annuler"), base::BindRepeating(&CloseCurrent)));
    follow_ = footer->AddChildView(MakeButton(
        Tr(u"Suivre"),
        base::BindRepeating(&WatchCard::Follow, base::Unretained(this))));
    Fill(follow_, /*on=*/true);
  }

  views::Textfield* field() { return field_; }

  // views::TextfieldController:
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override {
    if (event.type() == ui::EventType::kKeyPressed &&
        event.key_code() == ui::VKEY_RETURN) {
      Follow();
      return true;
    }
    return false;
  }

 private:
  SkColor Secondary() const {
    return dark_ ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;
  }
  SkColor Field() const {
    return dark_ ? tokens::kFieldDark : tokens::kFieldLight;
  }

  views::Label* AddLabel(const std::u16string& text,
                         const gfx::FontList& font,
                         SkColor color) {
    auto* label = AddChildView(std::make_unique<views::Label>(text));
    label->SetFontList(font);
    label->SetEnabledColor(color);
    label->SetAutoColorReadabilityEnabled(false);
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    label->SetMultiLine(true);
    label->SetMaximumWidth(kCardWidth - 2 * kMargin);
    return label;
  }

  // As the summary card's (page_summary.cc).
  std::unique_ptr<views::LabelButton> MakeButton(
      std::u16string text,
      views::Button::PressedCallback pressed) {
    auto button = std::make_unique<views::LabelButton>(std::move(pressed),
                                                       std::move(text));
    button->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(5, 10)));
    button->SetTextColor(
        views::Button::STATE_DISABLED,
        dark_ ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight);
    button->SetFocusBehavior(views::View::FocusBehavior::ACCESSIBLE_ONLY);
    Fill(button.get(), /*on=*/false);
    return button;
  }

  void Fill(views::LabelButton* button, bool on) {
    button->SetEnabledTextColors(
        on ? SK_ColorWHITE : (dark_ ? tokens::kTextDark : tokens::kTextLight));
    button->SetBackground(
        views::CreateRoundedRectBackground(on ? accent_ : Field(), 7.0f));
  }

  void Choose(int hours) {
    every_hours_ = hours;
    for (size_t i = 0; i < ai::kWatchEveryChoices.size(); ++i) {
      auto* button =
          static_cast<views::LabelButton*>(choices_->children()[i].get());
      const bool on = ai::kWatchEveryChoices[i] == hours;
      Fill(button, on);
      button->GetViewAccessibility().SetIsSelected(on);
      button->SchedulePaint();
    }
  }

  void Say(const std::u16string& text) {
    text_->SetText(text);
    PreferredSizeChanged();
    if (Current().delegate) {
      Current().delegate->SizeToContents();
    }
  }

  void Follow() {
    PageWatcher* watcher =
        profile_ ? PageWatcher::ForProfile(profile_.get()) : nullptr;
    if (!watcher || !follow_->GetEnabled()) {
      return;
    }
    follow_->SetEnabled(false);
    Say(Tr(u"Je lis la page…"));
    watcher->Add(url_, page_title_,
                 std::u16string(base::TrimWhitespace(field_->GetText(),
                                                     base::TRIM_ALL)),
                 every_hours_,
                 base::BindOnce(&WatchCard::OnAdded,
                                weak_factory_.GetWeakPtr()));
  }

  void OnAdded(PageWatcher::Added added) {
    switch (added) {
      case PageWatcher::Added::kYes:
        follow_->SetVisible(false);
        cancel_->SetText(Tr(u"Fermer"));
        Say(
            Tr(u"C’est noté. Vos pages suivies sont dans les Réglages de Bro, "
               u"sous Intelligence."));
        return;
      case PageWatcher::Added::kFull:
        Say(Tr(u"Vous suivez déjà 20 pages : retirez-en une dans les Réglages "
               u"de Bro."));
        break;
      case PageWatcher::Added::kRefused:
        Say(Tr(u"Bro ne suit pas cette adresse : elle n’est pas publique, ou "
               u"l’ouvrir peut faire quelque chose."));
        break;
      case PageWatcher::Added::kUnreachable:
        Say(Tr(u"Cette page n’a pas pu être lue."));
        break;
      case PageWatcher::Added::kSignIn:
        Say(Tr(u"Cette page demande de se connecter. Bro la lit sans votre "
               u"compte : il ne peut pas la suivre."));
        break;
      case PageWatcher::Added::kNoText:
        Say(Tr(u"Cette page n’affiche rien tant qu’elle n’est pas ouverte : "
               u"Bro ne peut pas la suivre."));
        break;
    }
    follow_->SetEnabled(true);
  }

  const base::WeakPtr<Profile> profile_;
  const GURL url_;
  const std::u16string page_title_;
  const bool dark_;
  const SkColor accent_;
  int every_hours_ = 6;
  raw_ptr<views::Label> text_ = nullptr;
  raw_ptr<views::Textfield> field_ = nullptr;
  raw_ptr<views::BoxLayoutView> choices_ = nullptr;
  raw_ptr<views::LabelButton> cancel_ = nullptr;
  raw_ptr<views::LabelButton> follow_ = nullptr;
  base::WeakPtrFactory<WatchCard> weak_factory_{this};
};

BEGIN_METADATA(WatchCard)
END_METADATA

}  // namespace

std::u16string WatchEveryLabel(int hours) {
  return hours == 1    ? Tr(u"Chaque heure")
         : hours == 24 ? Tr(u"Chaque jour")
                       : Tr(u"Toutes les 6 h");
}

bool CanWatchPage(SpacesController* controller,
                  content::WebContents* contents) {
  PageWatcher* watcher =
      controller ? PageWatcher::ForProfile(controller->profile()) : nullptr;
  return watcher && watcher->IsEnabled() && contents &&
         !contents->GetBrowserContext()->IsOffTheRecord() &&
         contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS();
}

void ShowWatchPanel(BrowserView* browser_view,
                    SpacesController* controller,
                    content::WebContents* contents) {
  if (!browser_view || !CanWatchPage(controller, contents)) {
    return;
  }
  CloseCurrent();
  const GURL url = contents->GetLastCommittedURL();
  std::u16string title = contents->GetTitle();
  if (title.empty()) {
    title = base::UTF8ToUTF16(spaces::SiteOf(url));
  }
  auto card = std::make_unique<WatchCard>(
      controller->profile(), url, title, IsDarkTheme(browser_view),
      spaces::AccentColor(controller->active_space().hue));
  views::Textfield* field = card->field();

  // Where the summary's card shows (page_summary.cc).
  const gfx::Rect page =
      browser_view->multi_contents_view()->GetBoundsInScreen();
  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      nullptr, views::BubbleBorder::TOP_RIGHT);
  delegate->set_parent_window(browser_view->GetWidget()->GetNativeView());
  delegate->SetAnchorRect(gfx::Rect(page.right() - 12, page.y() + 12, 1, 1));
  delegate->SetShowTitle(false);
  delegate->SetShowCloseButton(false);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->set_close_on_deactivate(true);
  delegate->set_fixed_width(kCardWidth);
  delegate->set_margins(gfx::Insets(kMargin));
  delegate->SetContentsView(std::move(card));
  delegate->SetInitiallyFocusedView(field);

  Shown& shown = Current();
  shown.delegate = std::move(delegate);
  shown.widget = views::BubbleDialogDelegate::CreateBubble(
      shown.delegate.get(), base::BindOnce([](views::Widget::ClosedReason) {
        Shown& shown = Current();
        motion::FadeOut(std::move(shown.widget), std::move(shown.delegate));
      }));
  motion::FadeIn(shown.widget.get());
  shown.widget->Show();
}

}  // namespace bro
