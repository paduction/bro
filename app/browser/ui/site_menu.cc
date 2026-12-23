#include "bro/browser/ui/site_menu.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/command_line.h"
#include "base/i18n/number_formatting.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/escape.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/adblock/adblock_hooks.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/adblock_shield.h"
#include "bro/browser/ui/auto_pip.h"
#include "bro/browser/ui/boost_panel.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_popover.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/capture.h"
#include "bro/browser/ui/command_bar.h"
#include "bro/browser/ui/forget_site.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/page_bar.h"
#include "bro/browser/ui/reader_mode.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/sidebar_view.h"
#include "bro/browser/ui/site_boost.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/browser/ui/watch_panel.h"
#include "bro/browser/ui/webkit_offer.h"
#include "bro/browser/webkit/webkit_choices.h"
#include "bro/browser/webkit/webkit_hook.h"
#include "bro/browser/webkit/webkit_page.h"
#include "bro/browser/webkit/webkit_sites.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ssl/chrome_security_state_util.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/bubble_anchor_util.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/extensions/extensions_toolbar_view_model.h"
#include "chrome/browser/ui/page_info/page_info_dialog.h"
#include "chrome/browser/ui/toolbar/toolbar_action_view_model.h"
#include "chrome/browser/ui/toolbar/toolbar_actions_model.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_desktop.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/prefs/pref_service.h"
#include "components/security_state/core/security_state.h"
#include "components/url_formatter/url_formatter.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"
#include "url/gurl.h"

namespace bro {

namespace {

// 296 px, 8 px around rows that keep 8 px inside: all texts and icons start
// on the same line, and only what the pointer is on has a tile.
constexpr int kWidth = 296;
constexpr int kPadding = 8;
constexpr int kInset = 8;
constexpr int kIcon = 16;
constexpr int kIconGap = 11;
constexpr int kTileRadius = 8;
constexpr int kActionHeight = 50;
constexpr int kRowHeight = 34;
constexpr int kSmallTile = 28;
// Beside their title as long as they fit, then in lines under it.
constexpr size_t kExtensionsInRow = 4;
constexpr int kExtensionColumns = 8;
constexpr char kWebStore[] = "https://chromewebstore.google.com/";

struct Colors {
  bool dark;
  SkColor text() const { return dark ? tokens::kTextDark : tokens::kTextLight; }
  SkColor secondary() const {
    return dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;
  }
  SkColor hair() const { return dark ? tokens::kHairDark : tokens::kHairLight; }
  SkColor hover() const {
    return dark ? tokens::kHoverStrongDark : tokens::kHoverStrongLight;
  }
  SkColor danger() const {
    return dark ? SkColorSetRGB(0xFF, 0x7B, 0x7B)
                : SkColorSetRGB(0xD0, 0x2B, 0x31);
  }
};

gfx::FontList Small() {
  return gfx::FontList().DeriveWithSizeDelta(-1);
}

gfx::FontList SemiBold() {
  return gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD);
}

// What the menu's buttons share: nothing behind them until the pointer is on
// them, then a tile that fades in.
class HoverButton : public views::Button {
  METADATA_HEADER(HoverButton, views::Button)

 public:
  HoverButton(PressedCallback callback, const std::u16string& name)
      : views::Button(std::move(callback)) {
    motion::FadeHover(this);
    GetViewAccessibility().SetName(name);
  }

 protected:
  void PaintTile(gfx::Canvas* canvas,
                 SkColor lit,
                 std::optional<SkColor> rest = std::nullopt) {
    const double part =
        GetState() == STATE_PRESSED ? 1 : hover_animation().GetCurrentValue();
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (rest) {
      flags.setColor(*rest);
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kTileRadius, flags);
    }
    if (part > 0) {
      flags.setColor(motion::Part(lit, part));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kTileRadius, flags);
    }
  }
};

BEGIN_METADATA(HoverButton)
END_METADATA

// An icon, its name under it if it has one, or an extension's image.
class Tile : public HoverButton {
  METADATA_HEADER(Tile, HoverButton)

 public:
  Tile(PressedCallback callback, std::u16string name)
      : HoverButton(std::move(callback), name) {
    SetTooltipText(name);
    SetPreferredSize(gfx::Size(kSmallTile, kSmallTile));
  }
  void set_icon(Icon icon) { icon_ = icon; }
  void set_caption(std::u16string caption) { caption_ = std::move(caption); }
  void set_image(ui::ImageModel image) {
    image_ = std::move(image);
    SchedulePaint();
  }
  // An image that comes or changes while the menu is open.
  void set_image_updates(base::CallbackListSubscription updates) {
    image_updates_ = std::move(updates);
  }
  void set_on(std::optional<SkColor> on) { on_ = on; }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const Colors colors{IsDarkTheme(this)};
    PaintTile(canvas, colors.hover(),
              on_ ? std::make_optional(SkColorSetA(*on_, 0x24)) : std::nullopt);
    const float cx = width() / 2.f;
    if (!image_.IsEmpty()) {
      constexpr int kImage = 18;
      const gfx::ImageSkia image = image_.Rasterize(GetColorProvider());
      canvas->DrawImageInt(image, 0, 0, image.width(), image.height(),
                           (width() - kImage) / 2, (height() - kImage) / 2,
                           kImage, kImage, /*filter=*/true);
      return;
    }
    auto shade = [&](SkColor color) {
      return GetEnabled() ? color : SkColorSetA(color, 0x59);
    };
    if (caption_.empty()) {
      PaintIcon(canvas, icon_,
                gfx::RectF(cx - 7.5f, (height() - 15) / 2.f, 15, 15),
                shade(colors.secondary()));
      return;
    }
    PaintIcon(canvas, icon_, gfx::RectF(cx - 9, 7, 18, 18),
              shade(on_ ? *on_ : colors.text()));
    canvas->DrawStringRectWithFlags(
        caption_, gfx::FontList().DeriveWithSizeDelta(-2),
        shade(colors.secondary()), gfx::Rect(0, 28, width(), 16),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  std::u16string caption_;
  Icon icon_ = Icon::kPlus;
  ui::ImageModel image_;
  base::CallbackListSubscription image_updates_;
  std::optional<SkColor> on_;
};

BEGIN_METADATA(Tile)
END_METADATA

// Equal columns, `gap` apart.
class Grid : public views::View {
  METADATA_HEADER(Grid, views::View)

 public:
  Grid(int columns, int tile_height, int gap)
      : columns_(columns), tile_height_(tile_height), gap_(gap) {}

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int rows =
        (static_cast<int>(children().size()) + columns_ - 1) / columns_;
    return gfx::Size(kWidth - 2 * kPadding,
                     rows * tile_height_ + std::max(0, rows - 1) * gap_);
  }
  void Layout(PassKey) override {
    const float tile =
        (width() - (columns_ - 1) * gap_) / static_cast<float>(columns_);
    for (size_t i = 0; i < children().size(); ++i) {
      const int column = static_cast<int>(i) % columns_;
      const int row = static_cast<int>(i) / columns_;
      children()[i]->SetBounds(static_cast<int>(column * (tile + gap_)),
                               row * (tile_height_ + gap_),
                               static_cast<int>(tile), tile_height_);
    }
  }

 private:
  const int columns_;
  const int tile_height_;
  const int gap_;
};

BEGIN_METADATA(Grid)
END_METADATA

// The line between two groups.
class Line : public views::View {
  METADATA_HEADER(Line, views::View)

 public:
  Line() { SetPreferredSize(gfx::Size(1, 13)); }
  void OnPaint(gfx::Canvas* canvas) override {
    canvas->FillRect(gfx::Rect(kInset, 6, width() - 2 * kInset, 1),
                     Colors{IsDarkTheme(this)}.hair());
  }
};

BEGIN_METADATA(Line)
END_METADATA

// The title of the extensions, which opens their page.
class TitleButton : public HoverButton {
  METADATA_HEADER(TitleButton, HoverButton)

 public:
  TitleButton(PressedCallback callback,
              std::u16string text,
              std::u16string name)
      : HoverButton(std::move(callback), name), text_(std::move(text)) {
    SetTooltipText(name);
    SetPreferredSize(gfx::Size(
        gfx::GetStringWidth(text_, gfx::FontList()) + 2 * kInset, kSmallTile));
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    const Colors colors{IsDarkTheme(this)};
    PaintTile(canvas, colors.hover());
    canvas->DrawStringRectWithFlags(
        text_, gfx::FontList(), colors.text(), GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  const std::u16string text_;
};

BEGIN_METADATA(TitleButton)
END_METADATA

// A row of the menu: an icon, a text and, when it leads somewhere, a word
// about it and an arrow.
class RowButton : public HoverButton {
  METADATA_HEADER(RowButton, HoverButton)

 public:
  enum class Kind {
    kOpens,
    // Red, its arrow too: the site is dangerous.
    kWarning,
    // Red, without an arrow: it erases something.
    kErases,
    // The menu's second page: back to the first, under the site's name.
    kBack,
  };

  RowButton(PressedCallback callback,
            Icon icon,
            std::u16string text,
            Kind kind = Kind::kOpens,
            std::u16string detail = {})
      : HoverButton(std::move(callback), text),
        icon_(icon),
        text_(std::move(text)),
        kind_(kind),
        detail_(std::move(detail)) {
    if (!detail_.empty()) {
      GetViewAccessibility().SetDescription(detail_);
    }
    SetPreferredSize(gfx::Size(kWidth - 2 * kPadding, kRowHeight));
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    const Colors colors{IsDarkTheme(this)};
    const bool red = kind_ == Kind::kWarning || kind_ == Kind::kErases;
    const SkColor text = red ? colors.danger() : colors.text();
    const SkColor quiet = red ? colors.danger() : colors.secondary();
    PaintTile(canvas, red ? SkColorSetA(colors.danger(), 0x1C) : colors.hover(),
              kind_ == Kind::kWarning
                  ? std::make_optional(SkColorSetA(colors.danger(), 0x18))
                  : std::nullopt);
    PaintIcon(canvas, icon_,
              gfx::RectF(kInset, (height() - kIcon) / 2.f, kIcon, kIcon), text);
    int right = width() - kInset;
    if (kind_ == Kind::kOpens || kind_ == Kind::kWarning) {
      right -= 13;
      PaintIcon(canvas, Icon::kChevron,
                gfx::RectF(right, (height() - 13) / 2.f, 13, 13), quiet);
      right -= 6;
    }
    if (!detail_.empty()) {
      const int detail_width = gfx::GetStringWidth(detail_, Small());
      right -= detail_width;
      canvas->DrawStringRectWithFlags(
          detail_, Small(), quiet, gfx::Rect(right, 0, detail_width, height()),
          gfx::Canvas::TEXT_ALIGN_RIGHT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
      right -= 8;
    }
    const int left = kInset + kIcon + kIconGap;
    canvas->DrawStringRectWithFlags(
        text_, kind_ == Kind::kBack ? SemiBold() : gfx::FontList(), text,
        gfx::Rect(left, 0, right - left, height()),
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  const Icon icon_;
  const std::u16string text_;
  const Kind kind_;
  const std::u16string detail_;
};

BEGIN_METADATA(RowButton)
END_METADATA

// The icon before a switch.
class IconView : public views::View {
  METADATA_HEADER(IconView, views::View)

 public:
  explicit IconView(Icon icon) : icon_(icon) {
    SetPreferredSize(gfx::Size(kIcon, kIcon));
  }
  void OnPaint(gfx::Canvas* canvas) override {
    PaintIcon(canvas, icon_, gfx::RectF(GetLocalBounds()),
              Colors{IsDarkTheme(this)}.text());
  }

 private:
  const Icon icon_;
};

BEGIN_METADATA(IconView)
END_METADATA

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
  label->SetElideBehavior(gfx::ELIDE_TAIL);
  label->SetSubpixelRenderingEnabled(false);
  label->SetBackgroundColor(SK_ColorTRANSPARENT);
  return label;
}

class Menu;
std::unique_ptr<Menu>& Instance() {
  static base::NoDestructor<std::unique_ptr<Menu>> instance;
  return *instance;
}
base::TimeTicks g_closed;

// The menu's two pages, one shown.
class MenuContents : public views::BoxLayoutView {
  METADATA_HEADER(MenuContents, views::BoxLayoutView)

 public:
  MenuContents() {
    SetOrientation(views::BoxLayout::Orientation::kVertical);
    SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
    AddAccelerator(ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE));
  }
  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    SiteMenu::Close();
    return true;
  }
};

BEGIN_METADATA(MenuContents)
END_METADATA

class Menu : public views::WidgetObserver {
 public:
  Menu(BrowserView* browser_view,
       SpacesController* controller,
       content::WebContents* contents,
       views::View* anchor,
       base::OnceClosure on_closed)
      : browser_view_(browser_view),
        controller_(controller->GetWeakPtr()),
        contents_(contents->GetWeakPtr()),
        on_closed_(std::move(on_closed)) {
    auto content = std::make_unique<MenuContents>();
    content_ = content.get();
    Fill(IsDarkTheme(anchor));
    auto frame = std::make_unique<PopoverFrame>(
        std::move(content), tokens::kRadiusPopover, gfx::Insets(kPadding));
    frame_ = frame.get();
    const gfx::Rect button = anchor->GetBoundsInScreen();
    corner_ = gfx::Point(button.right(), button.bottom() + 5);
    widget_ = ShowPopover(browser_view->GetWidget(), std::move(frame), Card(),
                          /*activatable=*/true, "BroSiteMenu");
    widget_->AddObserver(this);
  }

  ~Menu() override {
    Forget();
    if (widget_) {
      widget_->RemoveObserver(this);
      motion::FadeOut(std::move(widget_));
    }
    if (on_closed_) {
      std::move(on_closed_).Run();
    }
  }

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override {
    // Development aid: --bro-keep-site-menu, tested with Bro in the background.
    if (!active && !base::CommandLine::ForCurrentProcess()->HasSwitch(
                       "bro-keep-site-menu")) {
      SiteMenu::Close();
    }
  }
  void OnWidgetDestroying(views::Widget* widget) override {
    widget->RemoveObserver(this);
    Forget();
    // Its owner is its native window, gone with the browser's.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SiteMenu::Close));
  }

 private:
  // The views go with the window.
  void Forget() {
    content_ = nullptr;
    frame_ = nullptr;
    first_ = nullptr;
    second_ = nullptr;
    site_row_ = nullptr;
    back_row_ = nullptr;
  }

  // Where the menu is, as tall as the page shown.
  gfx::Rect Card() const {
    const gfx::Size size = frame_->CardSize(kWidth);
    return gfx::Rect(corner_.x() - size.width(), corner_.y(), size.width(),
                     size.height());
  }

  // "Réglages de ce site", or back.
  void ShowSecond(bool second) {
    views::View* comes = second ? second_ : first_;
    views::View* leaves = second ? first_ : second_;
    const views::View* focused = widget_->GetFocusManager()->GetFocusedView();
    const bool had_focus = focused && leaves->Contains(focused);
    leaves->SetVisible(false);
    comes->SetVisible(true);
    widget_->SetBounds(PopoverWindowBounds(Card()));
    widget_->LayoutRootViewIfNecessary();
    if (had_focus) {
      (second ? back_row_ : site_row_)->RequestFocus();
    }
    motion::Enter(comes, gfx::Vector2d(second ? 12 : -12, 0));
  }

  // Closes the menu, then runs `action` (which may open a window that takes
  // the focus, or show something where the menu is).
  views::Button::PressedCallback Then(base::RepeatingClosure action) {
    return base::BindRepeating(
        [](base::RepeatingClosure action) {
          SiteMenu::Close();
          base::SequencedTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
                                                                   action);
        },
        std::move(action));
  }
  // The same with what the actions need, while it is still there.
  struct Context {
    raw_ptr<BrowserView> browser_view;
    raw_ptr<SpacesController> controller;
    raw_ptr<content::WebContents> contents;
  };
  views::Button::PressedCallback ThenWith(
      base::RepeatingCallback<void(const Context&)> action) {
    return Then(base::BindRepeating(
        [](base::WeakPtr<SpacesController> controller,
           base::WeakPtr<content::WebContents> contents,
           BrowserView* browser_view,
           base::RepeatingCallback<void(const Context&)> action) {
          // The controller goes before its window.
          if (controller && contents) {
            action.Run({browser_view, controller.get(), contents.get()});
          }
        },
        controller_, contents_, browser_view_.get(), std::move(action)));
  }

  void Fill(bool dark) {
    const Colors colors{dark};
    const SkColor accent =
        spaces::AccentColor(controller_->active_space().hue);
    const GURL url = contents_->GetLastCommittedURL();
    const bool web = url.SchemeIsHTTPOrHTTPS();
    first_ = AddPage();
    AddActions(accent, web);
    first_->AddChildView(std::make_unique<Line>());
    AddExtensions(colors);
    if (!web) {
      return;
    }
    first_->AddChildView(std::make_unique<Line>());
    AddMain(colors, accent, url);
    second_ = AddPage();
    second_->SetVisible(false);
    AddSite(colors, accent, url);
  }

  views::BoxLayoutView* AddPage() {
    auto* page =
        content_->AddChildView(std::make_unique<views::BoxLayoutView>());
    page->SetOrientation(views::BoxLayout::Orientation::kVertical);
    page->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
    return page;
  }

  RowButton* AddRow(views::View* page,
                    Icon icon,
                    std::u16string text,
                    base::RepeatingCallback<void(const Context&)> action,
                    RowButton::Kind kind = RowButton::Kind::kOpens) {
    return page->AddChildView(std::make_unique<RowButton>(
        ThenWith(std::move(action)), icon, std::move(text), kind));
  }

  void AddActions(SkColor accent, bool web) {
    auto* grid = first_->AddChildView(
        std::make_unique<Grid>(/*columns=*/4, kActionHeight, /*gap=*/2));
    auto add = [&](Icon icon, std::u16string caption, std::u16string name,
                   base::RepeatingCallback<void(const Context&)> action) {
      auto* tile = grid->AddChildView(std::make_unique<Tile>(
          ThenWith(std::move(action)), std::move(name)));
      tile->set_icon(icon);
      tile->set_caption(std::move(caption));
      return tile;
    };
    add(Icon::kShare, Tr(u"Partager"), Tr(u"Partager la page"),
        base::BindRepeating([](const Context& c) {
          PageBar* bar = PageBar::ActiveIn(c.browser_view);
          SharePage(bar ? bar->site_button() : c.browser_view.get(),
                    c.contents->GetLastCommittedURL(), c.contents->GetTitle());
        }))
        ->SetEnabled(web);
    add(Icon::kCapture, Tr(u"Capture"), Tr(u"Capture d’écran"),
        base::BindRepeating(
            [](const Context& c) { StartCapture(c.browser_view); }));
    add(Icon::kLink, Tr(u"Lien"), Tr(u"Copier l’adresse"),
        base::BindRepeating([](const Context& c) {
          ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
              .WriteText(
                  base::UTF8ToUTF16(c.contents->GetVisibleURL().spec()));
        }));
    ReaderMode* reader = ReaderMode::Get(contents_.get());
    Tile* read =
        add(Icon::kBook, TrIn(u"lire", u"Lecture"), Tr(u"Mode lecture"),
            base::BindRepeating([](const Context& c) {
              ToggleReaderMode(c.controller);
            }));
    read->SetEnabled(reader && (reader->readable() || reader->is_open()));
    if (reader && reader->is_open()) {
      read->set_on(accent);
    }
  }

  void AddExtensions(const Colors& colors) {
    std::vector<std::pair<std::u16string, std::string>> sorted;
    ExtensionsToolbarViewModel* model = Extensions(browser_view_);
    const ToolbarActionsModel* actions =
        ToolbarActionsModel::Get(controller_->active_profile());
    if (model && actions) {
      for (const ToolbarActionsModel::ActionId& id : actions->action_ids()) {
        if (ToolbarActionViewModel* action = model->GetActionModelForId(id)) {
          sorted.emplace_back(action->GetActionName(), id);
        }
      }
      std::ranges::sort(sorted);
    }

    auto* row = first_->AddChildView(std::make_unique<views::BoxLayoutView>());
    row->SetInsideBorderInsets(gfx::Insets::VH(2, 0));
    row->SetBetweenChildSpacing(2);
    row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    row->AddChildView(std::make_unique<TitleButton>(
        ThenWith(base::BindRepeating([](const Context& c) {
          c.controller->OpenInNewTab(GURL("chrome://extensions"));
        })),
        Tr(u"Extensions"), Tr(u"Gérer les extensions")));
    row->SetFlexForView(row->AddChildView(std::make_unique<views::View>()), 1);

    views::View* tiles = row;
    if (sorted.size() > kExtensionsInRow) {
      tiles = first_->AddChildView(
          std::make_unique<Grid>(kExtensionColumns, kSmallTile, /*gap=*/4));
      tiles->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 3, 2, 3));
    }
    for (const auto& [name, id] : sorted) {
      auto* tile = tiles->AddChildView(std::make_unique<Tile>(
          ThenWith(base::BindRepeating(
              [](const std::string& id, const Context& c) {
                ExtensionsToolbarViewModel* model = Extensions(c.browser_view);
                ToolbarActionViewModel* action =
                    model ? model->GetActionModelForId(id) : nullptr;
                if (action) {
                  action->ExecuteUserAction(
                      ToolbarActionViewModel::InvocationSource::kMenuEntry);
                }
              },
              id)),
          name));
      SetExtensionIcon(tile, id);
      // Those out of the bar are only read from the disk now.
      tile->set_image_updates(
          model->GetActionModelForId(id)->RegisterIconUpdateObserver(
              base::BindRepeating(&Menu::SetExtensionIcon,
                                  base::Unretained(this),
                                  base::Unretained(tile), id)));
    }
    // Its "+" stays at the end of the title's line.
    row->AddChildView(std::make_unique<Tile>(
        ThenWith(base::BindRepeating([](const Context& c) {
          c.controller->OpenInNewTab(GURL(kWebStore));
        })),
        Tr(u"Ajouter des extensions")));
  }

  void SetExtensionIcon(Tile* tile, const std::string& id) {
    ExtensionsToolbarViewModel* model = Extensions(browser_view_);
    if (ToolbarActionViewModel* action =
            model ? model->GetActionModelForId(id) : nullptr) {
      tile->set_image(action->GetIcon(contents_.get(), gfx::Size(18, 18)));
    }
  }

  // What one changes often about the site, then the way to the rest.
  void AddMain(const Colors& colors, SkColor accent, const GURL& url) {
    const bool blocking = !AreAdsAllowedOnSite(contents_.get());
    const int blocked = adblock::BlockedOnPage(contents_.get());
    AddSwitch(first_, colors, accent, Icon::kShield, Tr(u"Anti-pub"),
              blocked == 1 ? Tr(u"1 pub ou traqueur bloqué")
                           : Tr(u"$1 pubs et traqueurs bloqués",
                                {base::FormatNumber(blocked)}),
              Tr(u"Désactivé sur ce site"), blocking,
              base::BindRepeating([](const Context& c, bool on) {
                SetAdsAllowedOnSite(c.contents, !on);
              }));
    // The page's engine now: a site Safari's opened may have led elsewhere.
    const auto* page = webkit::WebKitPage::FromWebContents(contents_.get());
    const bool safari = page && page->shown();
    // Only where it has a use: a site known to need it or chosen, or a page
    // that asked for a protected video.
    const auto* offer = WebKitOffer::FromWebContents(contents_.get());
    if (safari || webkit::IsWebKitSite(url) ||
        webkit::IsChosen(controller_->profile()->GetPrefs(), url) ||
        (offer && offer->refused())) {
      AddSwitch(
          first_, colors, accent, Icon::kPlay, Tr(u"Moteur de Safari"),
          Tr(u"Sans extensions ni anti-pub"), Tr(u"Pour les vidéos protégées"),
          safari, base::BindRepeating([](const Context& c, bool on) {
            webkit::SetOpensWithWebKit(c.controller->profile()->GetPrefs(),
                                       c.contents->GetLastCommittedURL(), on);
            webkit::OpenAgain(c.contents);
          }));
    }
    if (!SiteBoost::EditableSite(contents_.get()).empty()) {
      AddRow(first_, Icon::kBrush, Tr(u"Boost : changer l’apparence"),
             base::BindRepeating([](const Context& c) {
               BoostPanel::Show(c.browser_view, c.controller);
             }));
    }
    first_->AddChildView(std::make_unique<Line>());

    Icon icon = Icon::kSliders;
    std::u16string word;
    RowButton::Kind kind = RowButton::Kind::kOpens;
    if (const std::optional<security_state::SecurityLevel> level =
            Connection()) {
      const bool secure = *level == security_state::SECURE;
      const bool dangerous = *level == security_state::DANGEROUS;
      icon = secure ? Icon::kLock : Icon::kLockOpen;
      word = secure      ? Tr(u"Sécurisé")
             : dangerous ? Tr(u"Dangereux")
                         : Tr(u"Non sécurisé");
      if (dangerous) {
        kind = RowButton::Kind::kWarning;
      }
    }
    site_row_ = first_->AddChildView(std::make_unique<RowButton>(
        base::BindRepeating(&Menu::ShowSecond, base::Unretained(this), true),
        icon, Tr(u"Réglages de ce site"), kind, std::move(word)));
  }

  // A page of Safari's engine is judged by macOS: its lock is in the address
  // bar, and Chromium's panel knows nothing about it.
  std::optional<security_state::SecurityLevel> Connection() {
    const auto* page = webkit::WebKitPage::FromWebContents(contents_.get());
    if (page && page->shown()) {
      return std::nullopt;
    }
    return chrome_security_state::GetSecurityLevel(contents_.get());
  }

  void AddSwitch(views::View* page,
                 const Colors& colors,
                 SkColor accent,
                 Icon icon,
                 std::u16string title,
                 std::u16string text_on,
                 std::u16string text_off,
                 bool on,
                 base::RepeatingCallback<void(const Context&, bool)> change) {
    auto* row = page->AddChildView(std::make_unique<views::BoxLayoutView>());
    row->SetInsideBorderInsets(gfx::Insets::VH(6, kInset));
    row->SetBetweenChildSpacing(kIconGap);
    row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    row->AddChildView(std::make_unique<IconView>(icon));
    auto* texts = row->AddChildView(std::make_unique<views::BoxLayoutView>());
    texts->SetOrientation(views::BoxLayout::Orientation::kVertical);
    texts->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    row->SetFlexForView(texts, 1);
    AddLabel(texts, title, gfx::FontList(), colors.text());
    views::Label* label =
        AddLabel(texts, on ? text_on : text_off, Small(), colors.secondary());
    auto* toggle = row->AddChildView(std::make_unique<views::ToggleButton>());
    toggle->SetIsOn(on);
    toggle->SetThumbOnColor(SK_ColorWHITE);
    toggle->SetTrackOnColor(accent);
    toggle->GetViewAccessibility().SetName(title);
    // Kept open, as the switch moved shows what changed; the page or its bar
    // follows behind.
    toggle->SetCallback(base::BindRepeating(
        [](views::ToggleButton* toggle, views::Label* label,
           const std::u16string& text_on, const std::u16string& text_off,
           base::WeakPtr<SpacesController> controller,
           base::WeakPtr<content::WebContents> contents,
           BrowserView* browser_view,
           base::RepeatingCallback<void(const Context&, bool)> change) {
          label->SetText(toggle->GetIsOn() ? text_on : text_off);
          if (controller && contents) {
            change.Run({browser_view, controller.get(), contents.get()},
                       toggle->GetIsOn());
          }
        },
        base::Unretained(toggle), base::Unretained(label), std::move(text_on),
        std::move(text_off), controller_, contents_, browser_view_.get(),
        std::move(change)));
  }

  // The second page: the rest about the site, then what Bro keeps about it.
  void AddSite(const Colors& colors, SkColor accent, const GURL& url) {
    back_row_ = second_->AddChildView(std::make_unique<RowButton>(
        base::BindRepeating(&Menu::ShowSecond, base::Unretained(this), false),
        Icon::kBack,
        url_formatter::IDNToUnicode(
            url_formatter::StripWWW(std::string(url.host()))),
        RowButton::Kind::kBack));
    back_row_->SetTooltipText(Tr(u"Retour"));
    back_row_->GetViewAccessibility().SetDescription(Tr(u"Retour"));
    second_->AddChildView(std::make_unique<Line>());

    if (const std::optional<security_state::SecurityLevel> level =
            Connection()) {
      const bool secure = *level == security_state::SECURE;
      const bool dangerous = *level == security_state::DANGEROUS;
      AddRow(second_, secure ? Icon::kLock : Icon::kLockOpen,
             secure      ? Tr(u"Connexion sécurisée")
             : dangerous ? Tr(u"Site dangereux")
                         : Tr(u"Connexion non sécurisée"),
             base::BindRepeating([](const Context& c) {
               ShowPageInfoDialog(c.contents, base::DoNothing(),
                                  bubble_anchor_util::Anchor::kLocationBar);
             }),
             dangerous ? RowButton::Kind::kWarning : RowButton::Kind::kOpens);
    }
    const std::u16string pip = Tr(u"Quand vous changez d’onglet");
    AddSwitch(second_, colors, accent, Icon::kPip, Tr(u"Image dans l’image"),
              pip, pip, !IsAutoPipExcluded(controller_->profile(), url),
              base::BindRepeating([](const Context& c, bool on) {
                SetAutoPipExcluded(c.controller->profile(),
                                   c.contents->GetLastCommittedURL(), !on);
              }));
    const std::u16string dev = Tr(u"Adresse complète et outils · ⌃D");
    AddSwitch(second_, colors, accent, Icon::kCode, Tr(u"Mode développeur"),
              dev, dev, IsDevModeOn(controller_->profile()->GetPrefs(), url),
              base::BindRepeating([](const Context& c, bool on) {
                SetDevMode(c.controller->profile()->GetPrefs(),
                           c.contents->GetLastCommittedURL(), on);
              }));
    if (CanWatchPage(controller_.get(), contents_.get())) {
      AddRow(second_, Icon::kEye, Tr(u"Me prévenir si la page change"),
             base::BindRepeating([](const Context& c) {
               ShowWatchPanel(c.browser_view, c.controller, c.contents);
             }));
    }
    AddRow(second_, Icon::kSliders, Tr(u"Autorisations"),
           base::BindRepeating([](const Context& c) {
             chrome::ShowSiteSettings(c.browser_view->browser(),
                                      c.contents->GetLastCommittedURL());
           }));
    const std::string domain = ForgetSiteDomain(url);
    if (domain.empty()) {
      return;
    }
    AddRow(second_, Icon::kCookie, Tr(u"Cookies"),
           base::BindRepeating(
               [](const std::string& domain, const Context& c) {
                 c.controller->OpenInNewTab(
                     GURL("chrome://settings/content/all?searchSubpage=" +
                          base::EscapeQueryParamValue(domain,
                                                      /*use_plus=*/false)));
               },
               domain));
    second_->AddChildView(std::make_unique<Line>());
    AddRow(second_, Icon::kForget, Tr(u"Oublier ce site"),
           base::BindRepeating([](const Context& c) {
             // Asks first.
             SidebarView* sidebar =
                 SidebarView::ForWindow(c.browser_view->browser());
             if (sidebar && sidebar->command_bar()) {
               sidebar->command_bar()->ShowForgetSite(
                   c.contents->GetLastCommittedURL());
             }
           }),
           RowButton::Kind::kErases);
  }

  static ExtensionsToolbarViewModel* Extensions(BrowserView* browser_view) {
    SidebarView* sidebar = SidebarView::ForWindow(browser_view->browser());
    ExtensionsToolbarDesktop* extensions =
        sidebar ? sidebar->header()->extensions() : nullptr;
    return extensions ? extensions->GetToolbarViewModel() : nullptr;
  }

  const raw_ptr<BrowserView> browser_view_;
  base::WeakPtr<SpacesController> controller_;
  base::WeakPtr<content::WebContents> contents_;
  base::OnceClosure on_closed_;
  raw_ptr<MenuContents> content_ = nullptr;
  raw_ptr<PopoverFrame> frame_ = nullptr;
  // "Réglages de ce site" is the second (none: not a web page).
  raw_ptr<views::BoxLayoutView> first_ = nullptr;
  raw_ptr<views::BoxLayoutView> second_ = nullptr;
  raw_ptr<RowButton> site_row_ = nullptr;
  raw_ptr<RowButton> back_row_ = nullptr;
  // The card's top right corner, which stays from one page to the other.
  gfx::Point corner_;
  std::unique_ptr<views::Widget> widget_;
};

}  // namespace

// static
void SiteMenu::Show(BrowserView* browser_view,
                    SpacesController* controller,
                    content::WebContents* contents,
                    views::View* anchor,
                    base::OnceClosure on_closed) {
  Close();
  Instance() = std::make_unique<Menu>(browser_view, controller, contents,
                                      anchor, std::move(on_closed));
}

// static
void SiteMenu::Close() {
  if (std::unique_ptr<Menu> menu = std::move(Instance())) {
    g_closed = base::TimeTicks::Now();
  }
}

// static
bool SiteMenu::ClosedJustNow() {
  return base::TimeTicks::Now() - g_closed < base::Milliseconds(300);
}

}  // namespace bro
