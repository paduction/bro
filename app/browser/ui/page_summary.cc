#include "bro/browser/ui/page_summary.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/apple_ai.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/spaces_controller.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/text_elider.h"
#include "ui/views/background.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

constexpr int kCardWidth = 380;
// The page's text sent to the model (its window is about 4,000 tokens).
constexpr size_t kPageChars = 6000;
// For a question, bro-ai finds the parts that matter in a longer text.
constexpr size_t kAskChars = 200'000;
// The quoted passage shown under an answer.
constexpr size_t kQuoteChars = 280;

// The main block of the page (its article, else its main part), as text.
constexpr char16_t kPageText[] =
    u"(document.querySelector('article') || document.querySelector('main') "
    u"|| document.body || {innerText: ''}).innerText";

struct Colors {
  SkColor primary;
  SkColor secondary;
  SkColor tertiary;
  SkColor field;
  SkColor accent;
};

Colors ColorsFor(bool dark, SkColor accent) {
  return {dark ? tokens::kTextDark : tokens::kTextLight,
          dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight,
          dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight,
          dark ? tokens::kFieldDark : tokens::kFieldLight, accent};
}

views::Label* AddLabel(views::View* parent,
                       std::u16string text,
                       const gfx::FontList& font,
                       SkColor color) {
  auto* label = parent->AddChildView(std::make_unique<views::Label>(text));
  label->SetFontList(font);
  label->SetEnabledColor(color);
  label->SetAutoColorReadabilityEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetMultiLine(true);
  return label;
}

// The sparkles in their tile (like the shield's: 32 px, radius 8).
class SparkleTile : public views::View {
  METADATA_HEADER(SparkleTile, views::View)

 public:
  explicit SparkleTile(SkColor accent) : accent_(accent) {
    SetPreferredSize(gfx::Size(32, 32));
  }
  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetA(accent_, 0x24));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 8, flags);
    PaintIcon(canvas, Icon::kSparkle, gfx::RectF(8, 8, 16, 16), accent_);
  }

 private:
  SkColor accent_;
};

BEGIN_METADATA(SparkleTile)
END_METADATA

// A small rounded button: filled with the accent (`primary`), or a field.
std::unique_ptr<views::LabelButton> MakeButton(std::u16string text,
                                               views::Button::PressedCallback
                                                   pressed,
                                               const Colors& colors,
                                               bool primary) {
  auto button =
      std::make_unique<views::LabelButton>(std::move(pressed), std::move(text));
  button->SetEnabledTextColors(primary ? SK_ColorWHITE : colors.primary);
  button->SetTextColor(views::Button::STATE_DISABLED, colors.tertiary);
  button->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(5, 12)));
  button->SetBackground(views::CreateRoundedRectBackground(
      primary ? colors.accent : colors.field, 7.0f));
  button->SetFocusBehavior(views::View::FocusBehavior::ACCESSIBLE_ONLY);
  return button;
}

// The card: a header (sparkles, title, site), the text, and a footer (who
// answered, the buttons).
class AiCard : public views::BoxLayoutView {
  METADATA_HEADER(AiCard, views::BoxLayoutView)

 public:
  AiCard(std::u16string title, std::u16string subtitle, const Colors& colors)
      : colors_(colors) {
    SetOrientation(views::BoxLayout::Orientation::kVertical);
    SetBetweenChildSpacing(12);
    SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);

    auto* header = AddChildView(std::make_unique<views::BoxLayoutView>());
    header->SetBetweenChildSpacing(10);
    header->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    header->AddChildView(std::make_unique<SparkleTile>(colors.accent));
    auto* titles =
        header->AddChildView(std::make_unique<views::BoxLayoutView>());
    titles->SetOrientation(views::BoxLayout::Orientation::kVertical);
    titles->SetBetweenChildSpacing(1);
    header->SetFlexForView(titles, 1);
    AddLabel(titles, std::move(title),
             gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD),
             colors.primary);
    views::Label* site =
        AddLabel(titles, std::move(subtitle),
                 gfx::FontList().DeriveWithSizeDelta(-1), colors.secondary);
    site->SetMultiLine(false);
    site->SetElideBehavior(gfx::ELIDE_TAIL);

    text_ = AddLabel(this, Tr(u"Un instant…"), gfx::FontList(),
                     colors.secondary);
    text_->SetLineHeight(19);
    text_->SetMaximumWidth(kCardWidth - 32);

    footer_ = AddChildView(std::make_unique<views::BoxLayoutView>());
    footer_->SetBetweenChildSpacing(8);
    footer_->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    views::Label* by = AddLabel(footer_, Tr(u"Apple Intelligence, sur ce Mac"),
                                gfx::FontList().DeriveWithSizeDelta(-2),
                                colors.tertiary);
    by->SetMultiLine(false);
    footer_->SetFlexForView(by, 1);
  }

  void SetText(std::u16string text, bool done) {
    text_->SetText(std::move(text));
    text_->SetEnabledColor(done ? colors_.primary : colors_.secondary);
    PreferredSizeChanged();
  }

  // Where the answer comes from, under it.
  void SetQuote(std::u16string quote) {
    views::Label* label = AddLabel(
        this, std::move(quote), gfx::FontList().DeriveWithSizeDelta(-1),
        colors_.secondary);
    label->SetLineHeight(17);
    label->SetMaximumWidth(kCardWidth - 32);
    ReorderChildView(label, GetIndexOf(footer_).value());
    PreferredSizeChanged();
  }

  views::LabelButton* AddButton(std::u16string text,
                                views::Button::PressedCallback pressed,
                                bool primary) {
    return footer_->AddChildView(
        MakeButton(std::move(text), std::move(pressed), colors_, primary));
  }

 private:
  Colors colors_;
  raw_ptr<views::Label> text_ = nullptr;
  raw_ptr<views::BoxLayoutView> footer_ = nullptr;
};

BEGIN_METADATA(AiCard)
END_METADATA

// The card shown (one at a time), its bubble and its delegate.
struct Shown {
  std::unique_ptr<views::BubbleDialogDelegate> delegate;
  std::unique_ptr<views::Widget> widget;
  raw_ptr<AiCard> card = nullptr;
  // Answers for an older card are dropped.
  int generation = 0;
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

bool IsDark(BrowserView* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(
             view->GetColorProvider()->GetColor(ui::kColorWindowBackground));
}

// Shows a card at the top right of the page of `controller`'s window.
AiCard* ShowCard(SpacesController* controller,
                 std::u16string title,
                 std::u16string subtitle) {
  CloseCurrent();
  tabs::TabInterface* tab = controller->ActiveTab();
  BrowserView* browser_view =
      tab ? BrowserView::GetBrowserViewForBrowser(
                tab->GetBrowserWindowInterface())
          : nullptr;
  if (!browser_view) {
    return nullptr;
  }
  const Colors colors =
      ColorsFor(IsDark(browser_view),
                spaces::AccentColor(controller->active_space().hue));
  auto card = std::make_unique<AiCard>(std::move(title), std::move(subtitle),
                                       colors);
  AiCard* raw_card = card.get();

  const gfx::Rect page = browser_view->multi_contents_view()->GetBoundsInScreen();
  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      nullptr, views::BubbleBorder::TOP_RIGHT);
  delegate->set_parent_window(browser_view->GetWidget()->GetNativeView());
  delegate->SetAnchorRect(gfx::Rect(page.right() - 12, page.y() + 12, 1, 1));
  delegate->SetShowTitle(false);
  delegate->SetShowCloseButton(false);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->set_close_on_deactivate(true);
  delegate->set_fixed_width(kCardWidth);
  delegate->set_margins(gfx::Insets(16));
  delegate->SetContentsView(std::move(card));

  Shown& shown = Current();
  ++shown.generation;
  shown.delegate = std::move(delegate);
  shown.card = raw_card;
  shown.widget = views::BubbleDialogDelegate::CreateBubble(
      shown.delegate.get(), base::BindOnce([](views::Widget::ClosedReason) {
        // Closing: the widget, then its delegate, go later.
        Shown& shown = Current();
        shown.card = nullptr;
        ++shown.generation;
        motion::FadeOut(std::move(shown.widget), std::move(shown.delegate));
      }));
  motion::FadeIn(shown.widget.get());
  shown.widget->Show();
  return raw_card;
}

// The card of `generation`, if it still shows.
AiCard* CardOf(int generation) {
  return Current().generation == generation ? Current().card.get() : nullptr;
}

void Resize() {
  if (Current().delegate) {
    Current().delegate->SizeToContents();
  }
}

std::u16string HostOf(content::WebContents* contents) {
  return base::UTF8ToUTF16(contents->GetLastCommittedURL().host());
}

}  // namespace

void SummarizeActivePage(SpacesController* controller) {
  tabs::TabInterface* tab = controller->ActiveTab();
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  if (!contents || !contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
    return;
  }
  AiCard* card =
      ShowCard(controller, Tr(u"Résumé de la page"), HostOf(contents));
  if (!card) {
    return;
  }
  card->SetText(Tr(u"Résumé en cours…"), /*done=*/false);
  const int generation = Current().generation;
  contents->GetPrimaryMainFrame()->ExecuteJavaScriptInIsolatedWorld(
      kPageText,
      base::BindOnce(
          [](int generation, std::u16string title, GURL url,
             base::Value text) {
            std::string body = text.is_string() ? text.GetString() : "";
            if (body.size() > kPageChars) {
              body.resize(kPageChars);
            }
            ai::Summarize(
                title, url, body,
                base::BindOnce(
                    [](int generation, std::u16string summary, bool error) {
                      AiCard* card = CardOf(generation);
                      if (!card) {
                        return;
                      }
                      card->SetText(summary, !error);
                      if (!error) {
                        card->AddButton(
                            Tr(u"Copier"),
                            base::BindRepeating(
                                [](std::u16string text) {
                                  ui::ScopedClipboardWriter(
                                      ui::ClipboardBuffer::kCopyPaste)
                                      .WriteText(text);
                                  CloseCurrent();
                                },
                                summary),
                            /*primary=*/false);
                      }
                      Resize();
                    },
                    generation));
          },
          generation, contents->GetTitle(), contents->GetLastCommittedURL()),
      ISOLATED_WORLD_ID_CHROME_INTERNAL);
}

bool LooksLikeQuestion(std::u16string_view text) {
  const std::u16string trimmed(base::TrimWhitespace(text, base::TRIM_ALL));
  const std::vector<std::u16string> words = base::SplitString(
      base::ToLowerASCII(trimmed), u" \u00A0\u202F", base::TRIM_WHITESPACE,
      base::SPLIT_WANT_NONEMPTY);
  if (trimmed.ends_with(u'?')) {
    return words.size() >= 2;
  }
  static constexpr std::u16string_view kAsking[] = {
      u"combien", u"comment", u"où",   u"pourquoi", u"quand",  u"que",
      u"quel",    u"quelle",  u"quelles", u"quels", u"qui",    u"quoi",
      u"est-ce",  u"how",     u"what", u"when",     u"where",  u"which",
      u"who",     u"whose",   u"why",  u"does",     u"is",     u"are",
      u"can",
  };
  return words.size() >= 3 && std::ranges::contains(kAsking, words[0]);
}

void AskActivePage(SpacesController* controller, std::u16string question) {
  tabs::TabInterface* tab = controller->ActiveTab();
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  if (!contents || !contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
    return;
  }
  AiCard* card = ShowCard(controller, question, HostOf(contents));
  if (!card) {
    return;
  }
  card->SetText(Tr(u"Je lis la page…"), /*done=*/false);
  const int generation = Current().generation;
  contents->GetPrimaryMainFrame()->ExecuteJavaScriptInIsolatedWorld(
      // The whole page: prices and hours are often outside of the article.
      u"(document.body || {innerText: ''}).innerText",
      base::BindOnce(
          [](int generation, std::u16string title, GURL url,
             std::u16string question, base::Value text) {
            std::string body;
            base::TruncateUTF8ToByteSize(
                text.is_string() ? text.GetString() : "", kAskChars, &body);
            ai::Ask(title, url, body, question,
                    base::BindOnce(
                        [](int generation, std::u16string answer,
                           std::u16string quote, bool error) {
                          AiCard* card = CardOf(generation);
                          if (!card) {
                            return;
                          }
                          card->SetText(answer, !error);
                          if (!quote.empty()) {
                            if (quote.size() > kQuoteChars) {
                              quote = gfx::TruncateString(quote, kQuoteChars,
                                                          gfx::WORD_BREAK);
                            }
                            card->SetQuote(
                                Tr(u"Dans la page : « $1 »", {quote}));
                          }
                          Resize();
                        },
                        generation));
          },
          generation, contents->GetTitle(), contents->GetLastCommittedURL(),
          std::move(question)),
      ISOLATED_WORLD_ID_CHROME_INTERNAL);
}

namespace {

// The model's folders as today's groups (SpacesController::SetTopics): the
// lone tabs ("Divers") in none.
void ApplyGroups(SpacesController* controller,
                 const std::vector<ai::FolderSuggestion>& folders) {
  std::vector<std::pair<std::string, std::vector<tabs::TabInterface*>>> groups;
  for (const ai::FolderSuggestion& folder : folders) {
    if (folder.other) {
      continue;
    }
    std::vector<tabs::TabInterface*> members;
    for (int id : folder.tab_ids) {
      if (tabs::TabInterface* tab = tabs::TabHandle(id).Get()) {
        members.push_back(tab);
      }
    }
    groups.emplace_back(folder.name, std::move(members));
  }
  controller->SetTopics(groups);
}

}  // namespace

void TidyTodayTabs(SpacesController* controller) {
  std::vector<ai::TabForFolders> tabs;
  for (tabs::TabInterface* tab : controller->SharedTodayTabs()) {
    content::WebContents* contents = tab->GetContents();
    if (contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
      tabs.push_back({tab->GetHandle().raw_value(), contents->GetTitle(),
                      contents->GetLastCommittedURL().spec()});
    }
  }
  AiCard* card = ShowCard(
      controller, Tr(u"Ranger les onglets du jour"),
      Tr(u"$1 onglets", {base::NumberToString16(tabs.size())}));
  if (!card) {
    return;
  }
  if (tabs.size() < 3) {
    card->SetText(Tr(u"Il faut au moins 3 onglets du jour à ranger."),
                  /*done=*/true);
    Resize();
    return;
  }
  card->SetText(Tr(u"Apple Intelligence cherche des groupes…"),
                /*done=*/false);
  const int generation = Current().generation;
  ai::SuggestFolders(
      tabs,
      base::BindOnce(
          [](int generation, base::WeakPtr<SpacesController> controller,
             std::vector<ai::TabForFolders> tabs,
             std::vector<ai::FolderSuggestion> folders,
             std::u16string error) {
            AiCard* card = CardOf(generation);
            if (!card) {
              return;
            }
            if (!error.empty() || folders.empty()) {
              card->SetText(error.empty()
                                ? Tr(u"Apple Intelligence n’a pas trouvé de "
                                     u"groupes.")
                                : error,
                            /*done=*/true);
              Resize();
              return;
            }
            // "Voyage : Vols Paris → Lisbonne, Appartement…", one a line.
            std::u16string text;
            for (const ai::FolderSuggestion& folder : folders) {
              std::vector<std::u16string> titles;
              for (int id : folder.tab_ids) {
                for (const ai::TabForFolders& tab : tabs) {
                  if (tab.id == id) {
                    titles.push_back(tab.title);
                  }
                }
              }
              if (!text.empty()) {
                text += u"\n";
              }
              text += u"• " + base::UTF8ToUTF16(folder.name) + u" : " +
                      base::JoinString(titles, u", ");
            }
            card->SetText(text, /*done=*/true);
            card->AddButton(
                Tr(u"Ranger"),
                base::BindRepeating(
                    [](base::WeakPtr<SpacesController> controller,
                       std::vector<ai::FolderSuggestion> folders) {
                      CloseCurrent();
                      if (controller) {
                        ApplyGroups(controller.get(), folders);
                      }
                    },
                    controller, folders),
                /*primary=*/true);
            Resize();
          },
          generation, controller->GetWeakPtr(), tabs));
}

namespace {

// The today tabs the model can read (web pages).
std::vector<ai::TabForFolders> TodayTabsForFolders(
    SpacesController* controller) {
  std::vector<ai::TabForFolders> tabs;
  for (tabs::TabInterface* tab : controller->SharedTodayTabs()) {
    content::WebContents* contents = tab->GetContents();
    if (contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
      tabs.push_back({tab->GetHandle().raw_value(), contents->GetTitle(),
                      contents->GetLastCommittedURL().spec()});
    }
  }
  return tabs;
}

// Why nothing was tidied, in the AI card.
void ShowTidyMessage(SpacesController* controller,
                     size_t count,
                     const std::u16string& message) {
  if (AiCard* card = ShowCard(
          controller, Tr(u"Ranger les onglets du jour"),
          Tr(u"$1 onglets", {base::NumberToString16(count)}))) {
    card->SetText(message, /*done=*/true);
    Resize();
  }
}

}  // namespace

void TidyTodayTabsNow(SpacesController* controller,
                      base::OnceCallback<void(base::OnceClosure apply)> found) {
  std::vector<ai::TabForFolders> tabs = TodayTabsForFolders(controller);
  if (tabs.size() < 3) {
    ShowTidyMessage(controller, tabs.size(),
                    Tr(u"Il faut au moins 3 onglets du jour à ranger."));
    std::move(found).Run(base::OnceClosure());
    return;
  }
  ai::SuggestFolders(
      tabs,
      base::BindOnce(
          [](base::WeakPtr<SpacesController> controller, size_t count,
             base::OnceCallback<void(base::OnceClosure)> found,
             std::vector<ai::FolderSuggestion> folders,
             std::u16string error) {
            if (!controller) {
              std::move(found).Run(base::OnceClosure());
              return;
            }
            const bool any = std::ranges::any_of(
                folders, [](const ai::FolderSuggestion& folder) {
                  return !folder.other && folder.tab_ids.size() > 1;
                });
            if (!error.empty() || !any) {
              ShowTidyMessage(controller.get(), count,
                              error.empty()
                                  ? Tr(u"Apple Intelligence n’a pas trouvé "
                                       u"de groupes.")
                                  : error);
              std::move(found).Run(base::OnceClosure());
              return;
            }
            std::move(found).Run(base::BindOnce(
                [](base::WeakPtr<SpacesController> controller,
                   std::vector<ai::FolderSuggestion> folders) {
                  if (controller) {
                    ApplyGroups(controller.get(), folders);
                  }
                },
                controller, std::move(folders)));
          },
          controller->GetWeakPtr(), tabs.size(), std::move(found)));
}

}  // namespace bro
