#include "bro/browser/ui/sidebar_tab_row.h"

#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "bro/browser/spaces/pinned_entries.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/spaces/tab_space_registry.h"
#include "bro/browser/sync/bro_sync_service.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_menu.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/forget_site.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/short_titles.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/site_icon.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/browser/ui/video_pip.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "components/url_formatter/url_formatter.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/image/image_skia_operations.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/throbber.h"
#include "url/gurl.h"

namespace bro {

namespace {

constexpr int kRowInset = 6;      // Row background inside the sidebar.
constexpr int kContentInset = 8;  // Favicon inside the row.
constexpr int kIndent = 22;       // Per folder level (the mockup's).
constexpr int kFaviconSize = 16;
// In a folder: centered under the folder's icon, the title under its name.
constexpr int kFolderFaviconSize = 14;
constexpr int kFolderFaviconInset = 25;
constexpr int kGap = 8;
constexpr int kCloseSize = 20;
constexpr int kStateIconSize = 12;  // Split.
// The speaker, after the icon: a 14 px glyph in a button of 18.
constexpr int kSoundSize = 18;
// "/": the page is not the pinned link's any more.
constexpr int kAwayWidth = 5;
constexpr int kAwayGap = 6;
// Split favicons: 14 px tiles, 2 px apart, in a frame with 2 px padding.
constexpr int kSplitFaviconSize = 14;
constexpr int kSplitPadding = 2;
// The two things a dragged tab can make with a row (PaintDropChoice()).
constexpr float kDropIcon = 14;
constexpr float kDropGap = 4;

// Full screen on screen N: the first nine have a shortcut.
std::u16string FullscreenShortcut(size_t screen) {
  return screen < 9 ? shortcuts::ShortcutLabel(IDC_BRO_FULLSCREEN_ON_SCREEN_1 +
                                               static_cast<int>(screen))
                    : u"";
}

// A favicon without color: a sleeping tab's, a pinned site not open.
ui::ImageModel Faded(const ui::ImageModel& icon) {
  if (!icon.IsImage()) {
    return icon;
  }
  return ui::ImageModel::FromImageSkia(
      gfx::ImageSkiaOperations::CreateHSLShiftedImage(
          icon.GetImage().AsImageSkia(), color_utils::HSL{-1, 0.2, -1}));
}

// "Gmail — Inbox" → "Gmail": a split row joins short titles.
// Room around the favicon (in its view) for the news dot.
constexpr int kNewsPad = 5;

// The favicon, and its news (SpacesController::TabState::news): a red dot
// on its top right corner, in a gap cut in it. One view, so that the dot
// grows and tilts with it under the pointer.
class FaviconView : public views::ImageView {
  METADATA_HEADER(FaviconView, views::ImageView)

 public:
  FaviconView() = default;

  void SetNews(bool news) {
    if (news_ != news) {
      news_ = news;
      SchedulePaint();
    }
  }

  // The reduced sidebar has no room beside the icon: a speaker on its
  // bottom right corner, as on the favorites.
  void SetSpeaker(std::optional<Icon> speaker, SkColor color) {
    if (speaker_ != speaker || speaker_color_ != color) {
      speaker_ = speaker;
      speaker_color_ = color;
      SchedulePaint();
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::PointF dot(width() - kNewsPad - 1, kNewsPad + 1);
    constexpr float kSpeaker = 6;
    const gfx::PointF speaker(width() - kSpeaker, height() - kSpeaker);
    {
      gfx::ScopedCanvas scoped(canvas);
      if (news_) {
        ClipNewsDotGap(canvas, dot);
      }
      if (speaker_) {
        canvas->sk_canvas()->clipPath(
            SkPath::Circle(speaker.x(), speaker.y(), kSpeaker),
            SkClipOp::kDifference, /*do_anti_alias=*/true);
      }
      views::ImageView::OnPaint(canvas);
    }
    if (news_) {
      PaintNewsDot(canvas, dot, IsDarkTheme(this));
    }
    if (speaker_) {
      PaintIcon(canvas, *speaker_,
                gfx::RectF(speaker.x() - 5, speaker.y() - 5, 10, 10),
                speaker_color_);
    }
  }

 private:
  bool news_ = false;
  std::optional<Icon> speaker_;
  SkColor speaker_color_ = SK_ColorTRANSPARENT;
};

BEGIN_METADATA(FaviconView)
END_METADATA

// A small button of the row: its icon, on a tint under the pointer. With
// `on_hover` (run when the pointer comes and goes), nothing shows before: the
// way back to the pinned link, over the site's icon.
class RowIconButton : public views::Button {
  METADATA_HEADER(RowIconButton, views::Button)

 public:
  RowIconButton(PressedCallback callback,
                Icon icon,
                float icon_size,
                base::RepeatingClosure on_hover = {})
      : views::Button(std::move(callback)),
        icon_(icon),
        icon_size_(icon_size),
        on_hover_(std::move(on_hover)) {}

  void Set(Icon icon, const std::u16string& name) {
    icon_ = icon;
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
    SchedulePaint();
  }
  bool IsLit() const {
    return GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
  }

  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    if (on_hover_) {
      on_hover_.Run();
    }
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    const gfx::RectF bounds(GetLocalBounds());
    if (IsLit()) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(dark ? tokens::kHoverStrongDark
                          : tokens::kHoverStrongLight);
      canvas->DrawRoundRect(bounds, 5, flags);
    } else if (on_hover_) {
      return;
    }
    const gfx::PointF center = bounds.CenterPoint();
    PaintIcon(canvas, icon_,
              gfx::RectF(center.x() - icon_size_ / 2,
                         center.y() - icon_size_ / 2, icon_size_, icon_size_),
              dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight);
  }

 private:
  Icon icon_;
  const float icon_size_;
  const base::RepeatingClosure on_hover_;
};

BEGIN_METADATA(RowIconButton)
END_METADATA

std::u16string ShortTitle(const std::u16string& title) {
  size_t cut = std::u16string::npos;
  for (const char16_t* separator : {u" - ", u" — ", u" | ", u" · "}) {
    const size_t at = title.find(separator);
    if (at != std::u16string::npos && at > 0) {
      cut = std::min(cut, at);
    }
  }
  return cut == std::u16string::npos ? title : title.substr(0, cut);
}

// The split icon of the mockup: a window cut in two (side by side or
// stacked), or, for 3 or 4 pages, cut like they are laid out.
void DrawSplitIcon(gfx::Canvas* canvas,
                   const gfx::RectF& bounds,
                   const SplitGrid& grid,
                   SkColor color) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(1.2f);
  flags.setColor(color);
  gfx::RectF frame = bounds;
  frame.Inset(gfx::InsetsF::VH(bounds.height() * 0.14f, 0.6f));
  canvas->DrawRoundRect(frame, 2, flags);
  // Equal parts: the icon is too small for the actual shares.
  const size_t columns = std::max<size_t>(grid.columns.size(), 1);
  for (size_t c = 0; c < columns; ++c) {
    const float x = frame.x() + frame.width() * c / columns;
    if (c > 0) {
      canvas->DrawLine(gfx::PointF(x, frame.y()),
                       gfx::PointF(x, frame.bottom()), flags);
    }
    const int rows = c < grid.columns.size() ? grid.columns[c] : 1;
    for (int r = 1; r < rows; ++r) {
      const float y = frame.y() + frame.height() * r / rows;
      canvas->DrawLine(gfx::PointF(x, y),
                       gfx::PointF(x + frame.width() / columns, y), flags);
    }
  }
}

// Active row: white at 92 % with a soft shadow (light), white at 11 % (dark).
constexpr SkColor kActiveLight = SkColorSetARGB(0xEB, 0xFF, 0xFF, 0xFF);
constexpr SkColor kActiveDark = SkColorSetARGB(0x1C, 0xFF, 0xFF, 0xFF);
constexpr SkColor kActiveShadow = SkColorSetARGB(0x14, 0x00, 0x00, 0x00);

// Context menu commands.
enum Command {
  kPin = 1,
  kUnpin,
  kMoveToRoot,
  kCloseTab,
  kAddFavorite,
  kSplitRight,
  kSplitBelow,
  kSleep,
  kWake,
  kRename,
  kUnsplit,
  kReverseSplit,
  kToggleSplitLayout,
  kCloseSplit,
  kNewWindow,
  kDuplicate,
  kOpen,         // A pinned site that is not open.
  kReturnToLink,
  kUpdateLink,
  kMiniPlayer,
  kToggleSound,
  kFolderBase = 1000,  // kFolderBase + i: pin into / move to folder i.
  kScreenBase = 2000,  // kScreenBase + i: send to screen i + 1.
  kFullscreenBase = 3000,  // kFullscreenBase + i: full screen on screen i + 1.
};

}  // namespace

SidebarTabRow::SidebarTabRow(SpacesController* controller, RowSpec spec)
    : views::Button(base::BindRepeating(
          [](SidebarTabRow* row) {
            if (row->spec_.split) {
              // Back to the split's most recently used page.
              tabs::TabInterface* last = nullptr;
              for (tabs::TabInterface* t : row->tabs()) {
                if (!last || t->GetContents()->GetLastActiveTimeTicks() >
                                 last->GetContents()->GetLastActiveTimeTicks()) {
                  last = t;
                }
              }
              if (last) {
                row->controller_->ActivateTab(last);
              }
            } else if (tabs::TabInterface* tab = row->tab()) {
              row->controller_->ActivateTab(tab);
            } else if (!row->spec_.entry_id.empty()) {
              row->controller_->OpenEntry(row->spec_.entry_id);
            }
          },
          base::Unretained(this))),
      controller_(controller),
      spec_(std::move(spec)) {
  set_context_menu_controller(this);
  // Still under the pointer when it goes on one of the row's buttons: the ×
  // would otherwise go and come back as the pointer reaches it.
  SetNotifyEnterExitOnChild(true);
  // The hover's background fades in and out.
  SetAnimateOnStateChange(true);
  SetAnimationDuration(base::Milliseconds(160));

  favicon_ = AddChildView(std::make_unique<FaviconView>());
  favicon_->SetImageSize(gfx::Size(FaviconSize(), FaviconSize()));
  favicon_->SetCanProcessEventsWithinSubtree(false);

  title_ = AddChildView(std::make_unique<views::Label>());
  // The mockup's 13 px (a plain label would be Chromium's 12).
  title_->SetFontList(gfx::FontList());
  title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  title_->SetElideBehavior(gfx::ELIDE_TAIL);  // The mockup's "…".
  title_->SetAutoColorReadabilityEnabled(false);
  // Sits on translucent layers: no subpixel text.
  title_->SetSubpixelRenderingEnabled(false);
  title_->SetCanProcessEventsWithinSubtree(false);

  // × closes an open site; − takes a pinned one that is not open out of the
  // list.
  const bool removes = !spec_.tab && !spec_.entry_id.empty();
  close_ = AddChildView(views::CreateVectorImageButtonWithNativeTheme(
      base::BindRepeating(
          [](SidebarTabRow* row) {
            if (row->spec_.split) {
              row->controller_->Unsplit(row->tab());
            } else if (tabs::TabInterface* tab = row->tab()) {
              row->controller_->CloseTab(tab);
            } else if (!row->spec_.entry_id.empty()) {
              // Posted: unpinning rebuilds the list, this row included.
              base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                  FROM_HERE, base::BindOnce(&SpacesController::Unpin,
                                            row->controller_->GetWeakPtr(),
                                            row->spec_.entry_id));
            }
          },
          base::Unretained(this)),
      removes ? kRemoveIcon : kCloseIcon, removes ? 10 : 12));
  close_->SetTooltipText(spec_.split ? Tr(u"Séparer")
                         : removes   ? Tr(u"Désépingler")
                                     : Tr(u"Fermer l'onglet"));

  throbber_ = AddChildView(std::make_unique<views::Throbber>());
  throbber_->SetVisible(false);
  throbber_->SetCanProcessEventsWithinSubtree(false);

  if (!spec_.split && !spec_.entry_id.empty()) {
    // Over the site's icon, whose place it takes under the pointer.
    return_ = AddChildView(std::make_unique<RowIconButton>(
        base::BindRepeating(&SidebarTabRow::PostCommand, base::Unretained(this),
                            kReturnToLink),
        Icon::kReturn, 14,
        base::BindRepeating(&SidebarTabRow::ShowIcon,
                            base::Unretained(this))));
    static_cast<RowIconButton*>(return_.get())
        ->Set(Icon::kReturn, Tr(u"Revenir au lien d’origine"));
    return_->SetVisible(false);
  }
  sound_ = AddChildView(std::make_unique<RowIconButton>(
      base::BindRepeating(&SidebarTabRow::PostCommand, base::Unretained(this),
                          kToggleSound),
      Icon::kVolume, 14));
  sound_->SetVisible(false);
  pip_ = AddChildView(std::make_unique<RowIconButton>(
      base::BindRepeating(&SidebarTabRow::PostCommand, base::Unretained(this),
                          kMiniPlayer),
      Icon::kPip, 14));
  pip_->SetVisible(false);
}

SidebarTabRow::~SidebarTabRow() = default;

void SidebarTabRow::Update(bool active, bool compact) {
  if (!updated_) {
    active_fade_.SetSlideDuration(base::Milliseconds(130));
    active_fade_.Reset(active ? 1 : 0);
    updated_ = true;
  } else if (active_ != active) {
    active ? active_fade_.Show() : active_fade_.Hide();
  }
  active_ = active;
  compact_ = compact;
  favicon_->SetImageSize(gfx::Size(FaviconSize(), FaviconSize()));
  std::u16string title;
  title_url_ = GURL();
  state_ = {};
  away_ = false;
  split_favicons_.clear();
  if (spec_.split) {
    // One row for the split: favicons side by side, short titles joined.
    const std::vector<tabs::TabInterface*> members = tabs();
    std::vector<std::u16string> titles;
    state_.frozen = state_.sleeping = !members.empty();
    for (tabs::TabInterface* t : members) {
      TabUIHelper* helper = TabUIHelper::From(t);
      split_favicons_.push_back(helper->GetFavicon());
      titles.push_back(ShortTitle(helper->GetTitle()));
      const SpacesController::TabState member = controller_->StateOf(t);
      state_.frozen &= member.frozen;
      state_.sleeping &= member.sleeping;
      state_.audible |= member.audible;
      state_.muted |= member.muted;
      state_.news |= member.news;
    }
    title = base::JoinString(titles, u" · ");
    split_grid_ = controller_->SplitGridOf(tab());
    dimmed_ = state_.frozen || state_.sleeping;
    favicon_->SetImage(ui::ImageModel());
  } else if (tabs::TabInterface* t = tab()) {
    TabUIHelper* helper = TabUIHelper::From(t);
    state_ = controller_->StateOf(t);
    // The site's own icon first: not the page's, which may hold a count.
    ui::ImageModel favicon =
        StableSiteIcon(controller_->profile(),
                       t->GetContents()->GetLastCommittedURL(),
                       controller_->SiteIconReadyCallback());
    if (favicon.IsEmpty()) {
      favicon = helper->GetFavicon();
    }
    if ((state_.frozen || state_.sleeping) && favicon.IsImage()) {
      // Frozen reads without color: favicon desaturated to 40 %.
      favicon = ui::ImageModel::FromImageSkia(
          gfx::ImageSkiaOperations::CreateHSLShiftedImage(
              favicon.GetImage().AsImageSkia(), color_utils::HSL{-1, 0.2, -1}));
    }
    favicon_->SetImage(favicon);
    title = controller_->TitleOf(t);
    if (spaces::GetTabValue(t->GetHandle(), spaces::kTitleKey)
            .value_or("")
            .empty()) {
      title_url_ = t->GetContents()->GetLastCommittedURL();
    }
    // A pinned site the user named keeps its name.
    if (const spaces::PinnedEntry* entry = spaces::FindEntry(
            controller_->active_space().pinned, spec_.entry_id);
        entry && entry->renamed) {
      title = base::UTF8ToUTF16(entry->title);
      title_url_ = GURL();
    }
    away_ = controller_->IsAwayFromLink(t, spec_.entry_id);
    dimmed_ = state_.frozen || state_.sleeping;
  } else if (const spaces::PinnedEntry* entry = spaces::FindEntry(
                 controller_->active_space().pinned, spec_.entry_id)) {
    title = base::UTF8ToUTF16(entry->title);
    if (!entry->renamed) {
      title_url_ = GURL(entry->url);
    }
    dimmed_ = true;
    // Looked up again (an import may have brought it) while there is none.
    if (history_favicon_.IsEmpty() && !favicon_tracker_.HasTrackedTasks()) {
      FetchFavicon(entry->url);
    }
    ui::ImageModel stable =
        StableSiteIcon(controller_->profile(), GURL(entry->url),
                       controller_->SiteIconReadyCallback());
    // Not open: without color, as a sleeping tab's (the mockup's).
    favicon_->SetImage(Faded(stable.IsEmpty() ? history_favicon_ : stable));
    letter_ = title.empty() ? u"·" : title.substr(0, 1);
  }
  full_title_ = title;
  ShowTitle();
  std::u16string tooltip = title;
  if (away_) {
    if (const spaces::PinnedEntry* entry = spaces::FindEntry(
            controller_->active_space().pinned, spec_.entry_id)) {
      tooltip += u"\n" + Tr(u"Lien d’origine : $1",
                            {url_formatter::FormatUrl(GURL(entry->url))});
    }
  }
  SetTooltipText(tooltip);
  GetViewAccessibility().SetName(title);
  if (return_) {
    return_->SetVisible(away_ && !compact_);
  }
  ShowIcon();
  auto* favicon_view = static_cast<FaviconView*>(favicon_.get());
  favicon_view->SetNews(state_.news);
  const Icon speaker = state_.muted ? Icon::kMute : Icon::kVolume;
  const bool has_sound = state_.audible || state_.muted;
  sound_->SetVisible(has_sound && !compact_);
  static_cast<RowIconButton*>(sound_.get())
      ->Set(speaker, state_.muted ? Tr(u"Remettre le son")
                                  : Tr(u"Couper le son"));
  favicon_view->SetSpeaker(
      has_sound && compact_ && !spec_.split ? std::optional(speaker)
                                            : std::nullopt,
      spaces::AccentColor(controller_->active_space().hue));
  throbber_->SetVisible(state_.loading);
  if (state_.loading) {
    throbber_->Start();
  } else {
    throbber_->Stop();
  }

  if (GetColorProvider()) {
    const bool dark = IsDarkTheme();
    title_->SetEnabledColor(
        dimmed_ ? (dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight)
                : (dark ? tokens::kTextDark : tokens::kTextLight));
  }
  title_->SetVisible(!compact_ && !rename_field_);
  UpdateCloseVisibility();
  InvalidateLayout();
  SchedulePaint();
}

void SidebarTabRow::ShowTitle() {
  if (title_url_.is_empty() || compact_ || width() <= 0) {
    title_->SetText(full_title_);
    return;
  }
  // As at rest (Layout()): not shorter while the row is hovered.
  const int room = width() - RowInset() - 8 - TitleX();
  title_->SetText(ShortTitleFor(
      controller_->profile(),
      spec_.tab ? base::NumberToString(spec_.tab->raw_value())
                : spec_.entry_id,
      title_url_, full_title_, room, controller_->SiteIconReadyCallback()));
}

void SidebarTabRow::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  views::Button::OnBoundsChanged(previous_bounds);
  if (previous_bounds.width() != width()) {
    ShowTitle();
  }
}

gfx::Size SidebarTabRow::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(available_size.width().value_or(0), kHeight);
}

int SidebarTabRow::FaviconSize() const {
  return spec_.indent > 0 && !compact_ ? kFolderFaviconSize : kFaviconSize;
}

gfx::Rect SidebarTabRow::FaviconBounds() const {
  const int left = spec_.indent > 0 ? kRowInset + kFolderFaviconInset +
                                          (spec_.indent - 1) * kIndent
                                    : kRowInset + kContentInset;
  if (spec_.split) {
    // The frame of the split's favicons.
    const int count = std::max<int>(1, split_favicons_.size());
    const gfx::Size size(
        count * kSplitFaviconSize + (count + 1) * kSplitPadding,
        kSplitFaviconSize + 2 * kSplitPadding);
    const int y = (height() - size.height()) / 2;
    const int x =
        compact_ ? (width() - size.width()) / 2 : left - kSplitPadding;
    return gfx::Rect(gfx::Point(x, y), size);
  }
  const int size = FaviconSize();
  return gfx::Rect(compact_ ? (width() - size) / 2 : left,
                   (height() - size) / 2, size, size);
}

int SidebarTabRow::TitleX() const {
  int x = FaviconBounds().right();
  if (away_) {
    x += kAwayGap + kAwayWidth + kAwayGap - kGap;
  }
  // The speaker's glyph stands in the middle of its button.
  if (state_.audible || state_.muted) {
    x += kGap - 2 + kSoundSize - 4;
  }
  return x + kGap;
}

void SidebarTabRow::ShowIcon() {
  // The arrow back to the pinned link takes its place under the pointer.
  const bool returns = return_ && return_->GetVisible() &&
                       static_cast<RowIconButton*>(return_.get())->IsLit();
  favicon_->SetVisible(!favicon_->GetImageModel().IsEmpty() &&
                       !state_.loading && !returns);
  icon_hidden_ = returns;
  SchedulePaint();
}

void SidebarTabRow::PostCommand(int command_id) {
  // It may rebuild the list, this row and its button included.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SidebarTabRow::ExecuteCommand,
                                weak_factory_.GetWeakPtr(), command_id, 0));
}

void SidebarTabRow::Layout(PassKey) {
  const gfx::Rect favicon = FaviconBounds();
  // With room for the news dot (FaviconView), the icon centered.
  gfx::Rect favicon_view = favicon;
  favicon_view.Outset(kNewsPad);
  favicon_->SetBoundsRect(favicon_view);
  throbber_->SetBoundsRect(favicon);
  if (compact_) {
    return;
  }
  const int right = width() - RowInset();
  const int close_x = right - 6 - kCloseSize;
  close_->SetBounds(close_x, (height() - kCloseSize) / 2, kCloseSize,
                    kCloseSize);
  int title_right = close_->GetVisible() ? close_x - 4 : right - 8;
  if (pip_->GetVisible()) {
    title_right = close_x - 2 - kCloseSize;
    pip_->SetBounds(title_right, close_->y(), kCloseSize, kCloseSize);
    title_right -= 4;
  } else if (spec_.split && !close_->GetVisible()) {
    title_right -= kStateIconSize + 6;  // Room for its icon.
  }
  if (return_) {
    gfx::Rect over = favicon;
    over.Outset(3);
    return_->SetBoundsRect(over);
  }
  const int title_x = TitleX();
  sound_->SetBounds(title_x - kGap + 2 - kSoundSize,
                    (height() - kSoundSize) / 2, kSoundSize, kSoundSize);
  title_->SetBounds(title_x, 0, std::max(0, title_right - title_x), height());
  if (rename_field_) {
    rename_field_->SetBounds(title_x - 4, (height() - 22) / 2,
                             std::max(0, right - 8 - title_x + 4), 22);
  }
}

void SidebarTabRow::SetDropChoice(std::optional<DropChoice> choice) {
  if (drop_choice_ != choice) {
    drop_choice_ = choice;
    SchedulePaint();
  }
}

void SidebarTabRow::PaintDropChoice(gfx::Canvas* canvas) {
  const SkColor accent = drop_choice_->accent;
  gfx::RectF row(GetLocalBounds());
  row.Inset(gfx::InsetsF::VH(1, RowInset()));
  const bool both = drop_choice_->folder && drop_choice_->split;
  const float width = both ? (row.width() - kDropGap) / 2 : row.width();
  // The one that will be made is full; the other stays in sight, pale.
  auto zone = [&](float x, bool chosen, Icon icon, const std::u16string& text) {
    const gfx::RectF rect(x, row.y(), width, row.height());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(chosen ? accent : SkColorSetA(accent, 0x24));
    canvas->DrawRoundRect(rect, tokens::kRadiusRow, flags);
    const SkColor ink = chosen          ? SK_ColorWHITE
                        : IsDarkTheme() ? tokens::kTextSecondaryDark
                                        : tokens::kTextSecondaryLight;
    const gfx::FontList font = gfx::FontList().DeriveWithWeight(
        chosen ? gfx::Font::Weight::SEMIBOLD : gfx::Font::Weight::NORMAL);
    const int text_width = gfx::GetStringWidth(text, font);
    const bool fits = kDropIcon + 6 + text_width <= width - 8;
    const float content = fits ? kDropIcon + 6 + text_width : kDropIcon;
    const float left = rect.CenterPoint().x() - content / 2;
    PaintIcon(canvas, icon,
              gfx::RectF(left, rect.CenterPoint().y() - kDropIcon / 2,
                         kDropIcon, kDropIcon),
              ink);
    if (fits) {
      canvas->DrawStringRectWithFlags(
          text, font, ink,
          gfx::Rect(left + kDropIcon + 6, rect.y(), text_width + 1,
                    rect.height()),
          gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }
  };
  if (drop_choice_->folder) {
    zone(row.x(), !drop_choice_->split_chosen, Icon::kFolder,
         both ? Tr(u"Dossier") : Tr(u"Mettre dans un dossier"));
  }
  if (drop_choice_->split) {
    zone(row.right() - width, drop_choice_->split_chosen, Icon::kSplit,
         both ? Tr(u"Split") : Tr(u"Ouvrir en split"));
  }
}

void SidebarTabRow::PaintChildren(const views::PaintInfo& paint_info) {
  // What dropping a tab makes takes the place of the row's icon and title.
  if (!drop_choice_) {
    views::Button::PaintChildren(paint_info);
  }
}

void SidebarTabRow::SetInCard(bool in_card) {
  if (in_card_ != in_card) {
    in_card_ = in_card;
    InvalidateLayout();
    SchedulePaint();
  }
}

int SidebarTabRow::RowInset() const {
  return kRowInset + (in_card_ ? 4 : 0);
}

void SidebarTabRow::OnPaintBackground(gfx::Canvas* canvas) {
  if (drop_choice_) {
    PaintDropChoice(canvas);
    return;
  }
  const bool dark = IsDarkTheme();
  const double shown = active_fade_.GetCurrentValue();
  const double hover =
      GetState() == STATE_PRESSED ? 1.0 : hover_animation().GetCurrentValue();
  if (shown == 0 && hover == 0) {
    return;
  }
  gfx::RectF rect(GetLocalBounds());
  rect.Inset(gfx::InsetsF::VH(1, RowInset()));
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  if (hover > 0 && shown < 1) {
    flags.setColor(motion::Part(dark ? tokens::kHoverDark : tokens::kHoverLight,
                                hover * (1 - shown)));
    canvas->DrawRoundRect(rect, tokens::kRadiusRow, flags);
  }
  if (shown == 0) {
    return;
  }
  if (!dark) {
    flags.setColor(motion::Part(kActiveShadow, shown));
    gfx::RectF shadow = rect;
    shadow.Offset(0, 1);
    canvas->DrawRoundRect(shadow, tokens::kRadiusRow, flags);
  }
  flags.setColor(motion::Part(dark ? kActiveDark : kActiveLight, shown));
  canvas->DrawRoundRect(rect, tokens::kRadiusRow, flags);
}

void SidebarTabRow::PaintButtonContents(gfx::Canvas* canvas) {
  if (drop_choice_) {
    return;
  }
  const bool dark = IsDarkTheme();
  // The split's icon on the right, unless the close button takes that place.
  if (spec_.split && !compact_ && !close_->GetVisible()) {
    const gfx::RectF icon(width() - RowInset() - 8 - kStateIconSize,
                          (height() - kStateIconSize) / 2.0f, kStateIconSize,
                          kStateIconSize);
    DrawSplitIcon(canvas, icon, split_grid_,
                  dark ? tokens::kTextTertiaryDark
                       : tokens::kTextTertiaryLight);
  }
  // "/" after the icon: elsewhere than the pinned link (Arc's).
  if (away_ && !compact_) {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1.5f);
    flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
    flags.setColor(spaces::AccentColor(controller_->active_space().hue));
    const float x = FaviconBounds().right() + kAwayGap;
    const float y = height() / 2.0f;
    canvas->DrawLine(gfx::PointF(x, y + 5.5f),
                     gfx::PointF(x + kAwayWidth, y - 5.5f), flags);
  }
  if (spec_.split) {
    PaintSplitFavicons(canvas);
    return;
  }
  if (favicon_->GetVisible() || throbber_->GetVisible() || icon_hidden_ ||
      letter_.empty()) {
    return;
  }
  // No favicon in history yet: a letter tile, as in the design mockups.
  const gfx::Rect bounds = FaviconBounds();
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(SkColorSetA(
      spaces::AccentColor(controller_->active_space().hue), 0x99));
  canvas->DrawRoundRect(gfx::RectF(bounds), tokens::kRadiusFavicon, flags);
  canvas->DrawStringRectWithFlags(
      letter_,
      gfx::FontList().DeriveWithSizeDelta(-3).DeriveWithWeight(
          gfx::Font::Weight::SEMIBOLD),
      SK_ColorWHITE, bounds, gfx::Canvas::TEXT_ALIGN_CENTER);
}

void SidebarTabRow::PaintSplitFavicons(gfx::Canvas* canvas) {
  const gfx::Rect frame = FaviconBounds();
  const bool dark = IsDarkTheme();
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(1);
  flags.setColor(dark ? tokens::kHairDark : tokens::kHairLight);
  gfx::RectF border(frame);
  border.Inset(0.5f);
  canvas->DrawRoundRect(border, 6, flags);

  int x = frame.x() + kSplitPadding;
  const int y = frame.y() + kSplitPadding;
  for (const ui::ImageModel& favicon : split_favicons_) {
    if (favicon.IsEmpty()) {
      cc::PaintFlags tile;
      tile.setAntiAlias(true);
      tile.setColor(SkColorSetA(
          spaces::AccentColor(controller_->active_space().hue), 0x99));
      canvas->DrawRoundRect(
          gfx::RectF(x, y, kSplitFaviconSize, kSplitFaviconSize), 3.5f, tile);
    } else {
      gfx::ImageSkia image = favicon.Rasterize(GetColorProvider());
      if (dimmed_) {
        image = gfx::ImageSkiaOperations::CreateHSLShiftedImage(
            image, color_utils::HSL{-1, 0.2, -1});
      }
      canvas->DrawImageInt(image, 0, 0, image.width(), image.height(), x, y,
                           kSplitFaviconSize, kSplitFaviconSize, true);
    }
    x += kSplitFaviconSize + kSplitPadding;
  }
}

bool SidebarTabRow::OnMousePressed(const ui::MouseEvent& event) {
  // Middle click closes, like Chromium's tabs (not a whole split).
  if (event.IsMiddleMouseButton()) {
    if (tabs::TabInterface* t = spec_.split ? nullptr : tab()) {
      controller_->CloseTab(t);
    }
    return true;
  }
  if (event.IsOnlyLeftMouseButton()) {
    press_point_ = event.location();
    // Double-click on the name: rename it (a tab, or a pinned site).
    if (event.GetClickCount() == 2 && !compact_ && !spec_.split &&
        title_->bounds().Contains(event.location())) {
      StartRename();
      return true;
    }
  }
  return views::Button::OnMousePressed(event);
}

bool SidebarTabRow::OnMouseDragged(const ui::MouseEvent& event) {
  if (!drag_delegate_ || !event.IsOnlyLeftMouseButton() || compact_) {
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
  drag_delegate_->OnRowDragged(this, point);
  return true;
}

void SidebarTabRow::OnMouseReleased(const ui::MouseEvent& event) {
  if (!dragging_) {
    views::Button::OnMouseReleased(event);
    return;
  }
  // A drop, not a click.
  dragging_ = false;
  gfx::Point point = event.location();
  views::View::ConvertPointToScreen(this, &point);
  drag_delegate_->OnRowDropped(this, point);
}

void SidebarTabRow::OnMouseCaptureLost() {
  if (dragging_) {
    dragging_ = false;
    drag_delegate_->OnRowDragCanceled(this);
    return;
  }
  views::Button::OnMouseCaptureLost();
}

void SidebarTabRow::StateChanged(ButtonState old_state) {
  views::Button::StateChanged(old_state);
  // Pressed too: the × must not blink at each click.
  const bool hovered =
      GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
  if (hovered != hovered_) {
    hovered_ = hovered;
    // Not while dragged (the row went back to normal).
    AnimateIconHover(favicon_, hovered_, 1.18f, -8);
  }
  UpdateCloseVisibility();
  SchedulePaint();
}

void SidebarTabRow::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  BroMenu::ShowAt(
      this, point,
      base::BindRepeating(
          [](base::WeakPtr<SidebarTabRow> row) {
            return row ? row->MenuPage() : BroMenu::Page();
          },
          weak_factory_.GetWeakPtr()),
      spaces::AccentColor(controller_->active_space().hue));
}

BroMenu::Item SidebarTabRow::CommandItem(int command_id,
                                         std::u16string text,
                                         std::optional<Icon> icon,
                                         std::u16string shortcut) {
  BroMenu::Item item{.text = std::move(text),
                     .icon = icon,
                     .trailing = std::move(shortcut)};
  item.run = base::BindRepeating(&SidebarTabRow::ExecuteCommand,
                                 weak_factory_.GetWeakPtr(), command_id, 0);
  item.enabled = IsCommandIdEnabled(command_id);
  return item;
}

// The tab's menu, by what one comes for: on top, the four actions of every
// day; then what the page itself is doing (its pinned link left, its video,
// its sound), only when there is something to say; its place in the list;
// where else to open it; and last, what takes it away.
BroMenu::Page SidebarTabRow::MenuPage() {
  BroMenu::Page page;
  menu_folder_ids_.clear();
  tabs::TabInterface* t = tab();
  if (spec_.split) {
    page.actions.push_back(
        CommandItem(kUnsplit, Tr(u"Séparer"), Icon::kUnsplit,
                    shortcuts::ShortcutLabel(IDC_BRO_TOGGLE_SPLIT)));
    // Two pages only: 3 or 4 are placed by dragging.
    if (controller_->SplitTabsOf(t).size() == 2) {
      page.actions.push_back(
          CommandItem(kReverseSplit, Tr(u"Inverser"), Icon::kSwap));
      const bool stacked = controller_->IsSplitStacked(t);
      page.actions.push_back(CommandItem(
          kToggleSplitLayout, stacked ? Tr(u"Côte à côte") : Tr(u"Empiler"),
          stacked ? Icon::kSplit : Icon::kSplitH));
    }
    AddPlaying(page);
    AddElsewhere(page);
    BroMenu::Item close =
        CommandItem(kCloseSplit, Tr(u"Fermer les pages"), Icon::kX);
    close.separator_before = true;
    page.items.push_back(std::move(close));
    return page;
  }

  const spaces::PinnedTree& pinned = controller_->active_space().pinned;
  const spaces::PinnedEntry* entry =
      spaces::FindEntry(pinned, spec_.entry_id);
  BroMenu::Item rename =
      CommandItem(kRename, Tr(u"Renommer…"), Icon::kPencil);
  if (!t) {
    page.actions.push_back(CommandItem(kOpen, Tr(u"Ouvrir"), Icon::kToTab));
    rename.text = Tr(u"Renommer");
    page.actions.push_back(rename);
  }
  page.actions.push_back(
      entry ? CommandItem(kUnpin, Tr(u"Désépingler"), Icon::kUnpin)
            : CommandItem(kPin, Tr(u"Épingler"), Icon::kPin,
                          shortcuts::ShortcutLabel(IDC_BOOKMARK_THIS_TAB)));
  if (t) {
    page.actions.push_back(
        CommandItem(kAddFavorite, Tr(u"Favori"), Icon::kStar));
    page.actions.push_back(
        CommandItem(kDuplicate, Tr(u"Dupliquer"), Icon::kDuplicate));
    page.actions.push_back(
        CommandItem(kSplitRight, Tr(u"Split"), Icon::kSplit,
                    shortcuts::ShortcutLabel(IDC_BRO_TOGGLE_SPLIT)));
  }

  if (t && entry && away_) {
    BroMenu::Item back = CommandItem(
        kReturnToLink, Tr(u"Revenir au lien d’origine"), Icon::kReturn);
    back.section = Tr(u"Lien épinglé");
    page.items.push_back(std::move(back));
    page.items.push_back(
        CommandItem(kUpdateLink, Tr(u"Mettre à jour le lien"), Icon::kLink));
  }
  AddPlaying(page);

  // Its place in the list.
  const size_t first_place = page.items.size();
  if (t) {
    page.items.push_back(rename);
  }
  // Every folder, nested ones named by their path ("Lecture › Romans").
  std::vector<std::pair<std::string, std::u16string>> folders;
  auto add_folders = [&](auto& self, const spaces::PinnedTree& entries,
                         const std::u16string& prefix) -> void {
    for (const spaces::PinnedEntry& folder : entries) {
      if (!folder.is_folder()) {
        continue;
      }
      const std::u16string label = prefix + base::UTF8ToUTF16(folder.title);
      folders.emplace_back(folder.id, label);
      menu_folder_ids_.push_back(folder.id);
      self(self, folder.children, label + u" › ");
    }
  };
  add_folders(add_folders, pinned, u"");
  const bool in_folder = entry && spec_.indent > 0;
  if (!folders.empty()) {
    const std::u16string title =
        entry ? Tr(u"Déplacer vers") : Tr(u"Épingler dans");
    page.items.push_back(
        {.text = title,
         .icon = Icon::kFolder,
         .trailing = u"›",
         .page = base::BindRepeating(
             [](base::WeakPtr<SidebarTabRow> row, std::u16string title,
                std::vector<std::pair<std::string, std::u16string>> folders,
                bool in_folder) {
               BroMenu::Page page{.title = std::move(title)};
               for (size_t i = 0; row && i < folders.size(); ++i) {
                 page.items.push_back(row->CommandItem(
                     kFolderBase + static_cast<int>(i), folders[i].second,
                     Icon::kFolder));
               }
               if (row && in_folder) {
                 BroMenu::Item out = row->CommandItem(
                     kMoveToRoot, Tr(u"Sortir du dossier"), Icon::kBack);
                 out.separator_before = true;
                 page.items.push_back(std::move(out));
               }
               return page;
             },
             weak_factory_.GetWeakPtr(), title, folders, in_folder)});
  }
  if (first_place > 0 && first_place < page.items.size()) {
    page.items[first_place].separator_before = true;
  }
  if (!t) {
    return page;
  }

  AddElsewhere(page);
  if (state_.sleeping) {
    page.items.push_back(
        CommandItem(kWake, Tr(u"Réveiller l’onglet"), Icon::kReload));
  } else if (controller_->CanSleep(t)) {  // Not the page in sight.
    page.items.push_back(
        CommandItem(kSleep, Tr(u"Geler l’onglet"), Icon::kMoon));
  }

  // "Oublier ce site" (forget_site.h), after a word of what it does.
  const GURL url = t->GetContents()->GetLastCommittedURL();
  const size_t first_end = page.items.size();
  if (const std::string domain = ForgetSiteDomain(url); !domain.empty()) {
    page.items.push_back(
        {.text = Tr(u"Oublier ce site"),
         .icon = Icon::kForget,
         .trailing = u"›",
         .page = base::BindRepeating(
             [](base::WeakPtr<SpacesController> controller, GURL url,
                std::u16string domain) {
               BroMenu::Page page{
                   .title = Tr(u"Oublier $1", {domain}),
                   .text = Tr(u"Ses onglets se ferment, et ses cookies, ses "
                              u"données, son cache et son historique sont "
                              u"effacés, dans tous les Spaces. Vous y serez "
                              u"déconnecté.")};
               page.items.push_back(
                   {.text = Tr(u"Oublier $1", {domain}),
                    .icon = Icon::kForget,
                    .run = base::BindRepeating(
                        [](base::WeakPtr<SpacesController> controller,
                           GURL url) {
                          if (controller) {
                            controller->ForgetSite(url);
                          }
                        },
                        controller, url)});
               return page;
             },
             controller_->GetWeakPtr(), url, base::UTF8ToUTF16(domain))});
  }
  page.items.push_back(CommandItem(kCloseTab, Tr(u"Fermer l’onglet"), Icon::kX,
                                   shortcuts::ShortcutLabel(IDC_CLOSE_TAB)));
  page.items[first_end].separator_before = true;
  return page;
}

void SidebarTabRow::AddPlaying(BroMenu::Page& page) {
  const size_t first = page.items.size();
  if (VideoPip* video = Video()) {
    page.items.push_back(CommandItem(
        kMiniPlayer,
        video->IsInMiniPlayer() ? Tr(u"Remettre la vidéo dans la page")
                                : Tr(u"Mini lecteur"),
        Icon::kPip, shortcuts::ShortcutLabel(IDC_BRO_MINI_PLAYER)));
  }
  if (state_.audible || state_.muted) {
    page.items.push_back(
        CommandItem(kToggleSound,
                    state_.muted ? Tr(u"Remettre le son")
                                 : Tr(u"Couper le son"),
                    state_.muted ? Icon::kVolume : Icon::kMute));
  }
  if (first > 0 && first < page.items.size()) {
    page.items[first].separator_before = true;
  }
}

void SidebarTabRow::AddElsewhere(BroMenu::Page& page) {
  // The iPhone first: one gesture, used away from the desk.
  const size_t first = page.items.size();
  tabs::TabInterface* t = tab();
  sync::BroSyncService* sync =
      spec_.split ? nullptr
                  : sync::BroSyncService::ForProfile(controller_->profile());
  if (sync) {
    // iCloud sync: the page opens on the iPhone.
    for (const sync::BroSyncService::RemoteDevice& device :
         sync->OtherDevices()) {
      if (!device.is_iphone) {
        continue;
      }
      page.items.push_back(
          {.text = Tr(u"Envoyer à $1", {device.name}),
           .icon = Icon::kPhone,
           .run = base::BindRepeating(
               [](Profile* profile, tabs::TabHandle handle,
                  const std::string& device_id) {
                 tabs::TabInterface* tab = handle.Get();
                 sync::BroSyncService* sync =
                     sync::BroSyncService::ForProfile(profile);
                 if (tab && sync) {
                   sync->SendTab(
                       device_id,
                       tab->GetContents()->GetLastCommittedURL().spec(),
                       tab->GetContents()->GetTitle());
                 }
               },
               controller_->profile(), t->GetHandle(), device.id)});
    }
  }
  page.items.push_back(
      {.text = Tr(u"Ouvrir ailleurs"),
       .icon = Icon::kNewWindow,
       .trailing = u"›",
       .page = base::BindRepeating(
           [](base::WeakPtr<SidebarTabRow> row) {
             BroMenu::Page page{.title = Tr(u"Ouvrir ailleurs")};
             if (!row) {
               return page;
             }
             page.items.push_back(row->CommandItem(
                 kNewWindow, Tr(u"Dans une nouvelle fenêtre"),
                 Icon::kNewWindow,
                 shortcuts::ShortcutLabel(IDC_BRO_MOVE_TO_NEW_WINDOW)));
             if (!row->spec_.split) {
               page.items.push_back(row->CommandItem(
                   kSplitBelow, Tr(u"En split, en bas"), Icon::kSplitH));
             }
             row->AddFullscreen(page);
             row->AddScreens(page);
             return page;
           },
           weak_factory_.GetWeakPtr())});
  page.items[first].separator_before = first > 0;
}

void SidebarTabRow::AddFullscreen(BroMenu::Page& page) {
  std::vector<size_t> others;
  const size_t current = controller_->CurrentScreen();
  for (size_t i = 0; i < SpacesController::Screens().size(); ++i) {
    if (i != current) {
      others.push_back(i);
    }
  }
  auto label = [](size_t screen) {
    return base::NumberToString16(screen + 1);
  };
  if (others.size() == 1) {
    page.items.push_back(CommandItem(
        kFullscreenBase + static_cast<int>(others[0]),
        Tr(u"Plein écran sur l’écran $1", {label(others[0])}),
        Icon::kFullscreen,
        FullscreenShortcut(others[0])));
    return;
  }
  if (others.empty()) {
    return;
  }
  BroMenu::Item item = CommandItem(kFullscreenBase - 1,
                                   Tr(u"Plein écran sur un autre écran"),
                                   Icon::kFullscreen);
  item.run.Reset();
  item.page = base::BindRepeating(
      [](base::WeakPtr<SidebarTabRow> row, std::vector<size_t> others) {
        BroMenu::Page page{.title = Tr(u"Plein écran sur un autre écran")};
        for (size_t i = 0; row && i < others.size(); ++i) {
          page.items.push_back(row->CommandItem(
              kFullscreenBase + static_cast<int>(others[i]),
              Tr(u"Écran $1", {base::NumberToString16(others[i] + 1)}),
              Icon::kMonitor,
              FullscreenShortcut(others[i])));
        }
        return page;
      },
      weak_factory_.GetWeakPtr(), std::move(others));
  page.items.push_back(std::move(item));
}

void SidebarTabRow::AddScreens(BroMenu::Page& page) {
  std::vector<gfx::Rect> displays;
  for (const display::Display& display : SpacesController::Screens()) {
    displays.push_back(display.bounds());
  }
  if (displays.size() < 2) {
    return;  // Nowhere else to send it.
  }
  page.screens = BroMenu::MakeScreens(
      displays, controller_->CurrentScreen(),
      base::BindRepeating(
          [](base::WeakPtr<SidebarTabRow> row, size_t screen) {
            if (row) {
              row->ExecuteCommand(kScreenBase + static_cast<int>(screen), 0);
            }
          },
          weak_factory_.GetWeakPtr()));
}

bool SidebarTabRow::IsCommandIdEnabled(int command_id) const {
  tabs::TabInterface* t = tab();
  switch (command_id) {
    case kNewWindow:
      return controller_->CanMoveToNewWindow(t);
    case kSplitRight:
    case kSplitBelow:
      return controller_->CanOpenInSplit(t);
    case kSleep:
      return controller_->CanSleep(t);
    default:
      break;
  }
  if (command_id >= kFullscreenBase) {
    return true;
  }
  if (command_id >= kScreenBase) {
    return static_cast<size_t>(command_id - kScreenBase) !=
           controller_->CurrentScreen();
  }
  return true;
}

void SidebarTabRow::ExecuteCommand(int command_id, int event_flags) {
  tabs::TabInterface* t = tab();
  // A tab of another window (every window lists them all): it comes here
  // first, then the command applies to it, here.
  const bool in_place = command_id == kCloseTab || command_id == kMiniPlayer ||
                        command_id == kToggleSound ||
                        command_id == kReturnToLink ||
                        command_id == kUpdateLink;
  if (t && !in_place && SpacesController::OwnerOf(t) &&
      SpacesController::OwnerOf(t) != controller_.get()) {
    controller_->BringHere(t);
  }
  const bool pinned_site =
      spaces::FindEntry(controller_->active_space().pinned, spec_.entry_id);
  if (command_id >= kFullscreenBase) {
    if (t) {
      controller_->SendToScreenFullscreen(t, command_id - kFullscreenBase);
    }
    return;
  }
  if (command_id >= kScreenBase) {
    if (t) {
      controller_->SendToScreen(t, command_id - kScreenBase);
    }
    return;
  }
  if (command_id >= kFolderBase) {
    const size_t index = command_id - kFolderBase;
    if (index >= menu_folder_ids_.size()) {
      return;
    }
    if (pinned_site) {
      controller_->MoveEntry(spec_.entry_id, menu_folder_ids_[index]);
    } else if (t) {
      controller_->PinTab(t, menu_folder_ids_[index]);
    }
    return;
  }
  switch (command_id) {
    case kPin:
      if (t) {
        controller_->PinTab(t, "");
      }
      break;
    case kUnpin:
      controller_->Unpin(spec_.entry_id);
      break;
    case kMoveToRoot:
      controller_->MoveEntry(spec_.entry_id, "");
      break;
    case kCloseTab:
      if (t) {
        controller_->CloseTab(t);
      }
      break;
    case kDuplicate:
      if (t) {
        controller_->DuplicateTab(t);
      }
      break;
    case kAddFavorite:
      if (t) {
        controller_->AddFavorite(t);
      }
      break;
    case kOpen:
      controller_->OpenEntry(spec_.entry_id);
      break;
    case kReturnToLink:
      controller_->ReturnToLink(spec_.entry_id);
      break;
    case kUpdateLink:
      controller_->UpdateLink(spec_.entry_id);
      break;
    case kMiniPlayer:
      if (VideoPip* video = Video()) {
        video->Toggle();
      }
      break;
    case kToggleSound: {
      // A split's pages together. Telling the list may delete this row.
      SpacesController* controller = controller_;
      const bool mute = !state_.muted;
      for (tabs::TabInterface* page : tabs()) {
        controller->SetMuted(page, mute);
      }
      break;
    }
    case kSplitRight:
    case kSplitBelow:
      controller_->OpenInSplit(t, command_id == kSplitBelow);
      break;
    case kSleep:
      controller_->SleepTab(t);
      break;
    case kRename:
      StartRename();
      break;
    case kWake:
      if (t) {
        controller_->ActivateTab(t);
      }
      break;
    case kUnsplit:
      controller_->Unsplit(t);
      break;
    case kReverseSplit:
      controller_->ReverseSplit(t);
      break;
    case kToggleSplitLayout:
      controller_->ToggleSplitLayout(t);
      break;
    case kNewWindow:
      controller_->MoveToNewWindow(t);
      break;
    case kCloseSplit: {
      // Closing the first page may delete this row: no member access after.
      SpacesController* controller = controller_;
      std::vector<tabs::TabHandle> members;
      for (tabs::TabInterface* member : tabs()) {
        members.push_back(member->GetHandle());
      }
      for (const tabs::TabHandle& member : members) {
        if (tabs::TabInterface* page = member.Get()) {
          controller->CloseTab(page);
        }
      }
      break;
    }
  }
}

ui::ImageModel SidebarTabRow::DragIcon() const {
  if (spec_.split && !split_favicons_.empty()) {
    return split_favicons_.front();
  }
  return favicon_->GetImageModel();
}

std::u16string SidebarTabRow::DragTitle() const {
  return full_title_;
}

void SidebarTabRow::StartRename() {
  const spaces::PinnedEntry* entry =
      spaces::FindEntry(controller_->active_space().pinned, spec_.entry_id);
  if (rename_field_ || (!entry && (!tab() || spec_.split))) {
    return;
  }
  rename_field_ = AddChildView(std::make_unique<InlineRenameField>(
      full_title_,
      entry ? Tr(u"Nom du site") : Tr(u"Nom de l’onglet"),
      spaces::AccentColor(controller_->active_space().hue),
      /*semibold=*/false,
      base::BindOnce(&SidebarTabRow::EndRename, weak_factory_.GetWeakPtr())));
  title_->SetVisible(false);
  InvalidateLayout();
  rename_field_->Begin();
}

void SidebarTabRow::EndRename(std::optional<std::u16string> text) {
  if (!rename_field_) {
    return;
  }
  RemoveChildViewT(rename_field_.ExtractAsDangling());
  title_->SetVisible(!compact_);
  InvalidateLayout();
  if (text) {
    // May rebuild the list (and delete this row): last thing done here.
    if (spaces::FindEntry(controller_->active_space().pinned,
                          spec_.entry_id)) {
      controller_->RenameEntry(spec_.entry_id, base::UTF16ToUTF8(*text));
    } else if (tabs::TabInterface* t = tab()) {
      controller_->RenameTab(t, *text);
    }
  }
}

tabs::TabInterface* SidebarTabRow::tab() const {
  return spec_.tab ? spec_.tab->Get() : nullptr;
}

std::vector<tabs::TabInterface*> SidebarTabRow::tabs() const {
  tabs::TabInterface* t = tab();
  if (!t) {
    return {};
  }
  if (spec_.split) {
    return controller_->SplitTabsOf(t);
  }
  return {t};
}

bool SidebarTabRow::IsDarkTheme() const {
  return color_utils::IsDark(
      GetColorProvider()->GetColor(ui::kColorWindowBackground));
}

VideoPip* SidebarTabRow::Video() const {
  for (tabs::TabInterface* t : tabs()) {
    if (VideoPip* video = VideoPip::For(t->GetContents());
        video->IsAvailable()) {
      return video;
    }
  }
  return nullptr;
}

void SidebarTabRow::UpdateCloseVisibility() {
  // On hover only (mockup), the active row included; and on a pinned site
  // that is not open (−).
  const bool visible =
      !compact_ && hovered_ && (tab() || !spec_.entry_id.empty());
  // Its video, beside it.
  VideoPip* video = visible ? Video() : nullptr;
  if (video) {
    static_cast<RowIconButton*>(pip_.get())
        ->Set(Icon::kPip, video->IsInMiniPlayer()
                              ? Tr(u"Remettre la vidéo dans la page")
                              : Tr(u"Mini lecteur"));
  }
  if (close_->GetVisible() != visible || pip_->GetVisible() != !!video) {
    close_->SetVisible(visible);
    pip_->SetVisible(!!video);
    InvalidateLayout();
  }
}

void SidebarTabRow::FetchFavicon(const std::string& url) {
  FetchSiteIcon(controller_->active_profile(), GURL(url),
                base::BindOnce(&SidebarTabRow::OnFaviconFetched,
                               base::Unretained(this)),
                &favicon_tracker_);
}

void SidebarTabRow::OnFaviconFetched(ui::ImageModel icon) {
  if (icon.IsEmpty()) {
    return;
  }
  history_favicon_ = std::move(icon);
  const spaces::PinnedEntry* entry =
      spaces::FindEntry(controller_->active_space().pinned, spec_.entry_id);
  if (!tab() && !(entry && !StableSiteIcon(controller_->profile(),
                                           GURL(entry->url), {})
                                .IsEmpty())) {
    favicon_->SetImage(Faded(history_favicon_));
    favicon_->SetVisible(true);
    SchedulePaint();
  }
}

BEGIN_METADATA(SidebarTabRow)
END_METADATA

}  // namespace bro
