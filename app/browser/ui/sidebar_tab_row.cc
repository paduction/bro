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
#include "bro/browser/ui/resource_sampler.h"
#include "bro/browser/ui/short_titles.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/site_icon.h"
#include "bro/browser/ui/spaces_controller.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/performance_controls/tab_resource_usage_collector.h"
#include "chrome/browser/ui/performance_controls/tab_resource_usage_tab_helper.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "components/performance_manager/public/resource_attribution/page_context.h"
#include "components/performance_manager/public/resource_attribution/queries.h"
#include "components/performance_manager/public/resource_attribution/query_results.h"
#include "components/vector_icons/vector_icons.h"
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
constexpr int kStateIconSize = 12;  // Speaker, split.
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

constexpr base::TimeDelta kCpuSampleInterval = base::Milliseconds(1500);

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

  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::PointF dot(width() - kNewsPad - 1, kNewsPad + 1);
    {
      gfx::ScopedCanvas scoped(canvas);
      if (news_) {
        ClipNewsDotGap(canvas, dot);
      }
      views::ImageView::OnPaint(canvas);
    }
    if (news_) {
      PaintNewsDot(canvas, dot, IsDarkTheme(this));
    }
  }

 private:
  bool news_ = false;
};

BEGIN_METADATA(FaviconView)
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

  metrics_ = AddChildView(std::make_unique<views::Label>());
  metrics_->SetFontList(gfx::FontList().DeriveWithSizeDelta(-2));
  metrics_->SetAutoColorReadabilityEnabled(false);
  // Sits on translucent layers: no subpixel text.
  metrics_->SetSubpixelRenderingEnabled(false);
  metrics_->SetCanProcessEventsWithinSubtree(false);
  metrics_->SetVisible(false);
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
  SetTooltipText(title);
  GetViewAccessibility().SetName(title);
  favicon_->SetVisible(!favicon_->GetImageModel().IsEmpty() && !state_.loading);
  static_cast<FaviconView*>(favicon_.get())->SetNews(state_.news);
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
  if (GetColorProvider()) {
    metrics_->SetEnabledColor(IsDarkTheme() ? tokens::kTextTertiaryDark
                                            : tokens::kTextTertiaryLight);
  }
  UpdateMetricsText();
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
  const int room =
      width() - RowInset() - 8 - FaviconBounds().right() - kGap;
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
  if (metrics_->GetVisible()) {
    const int metrics_width = metrics_->GetPreferredSize().width();
    metrics_->SetBounds(title_right - metrics_width, 0, metrics_width,
                        height());
    title_right = metrics_->x() - 6;
  } else if (state_.audible || state_.frozen || state_.sleeping ||
             spec_.split) {
    title_right -= kStateIconSize + 6;  // Room for its icon.
  }
  const int title_x = favicon.right() + kGap;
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
  // Speaker (audio) or split on the right, unless hovered:
  // metrics and the close button take that place.
  if (!compact_ && !hovered_ && !close_->GetVisible()) {
    const gfx::RectF icon(width() - RowInset() - 8 - kStateIconSize,
                          (height() - kStateIconSize) / 2.0f, kStateIconSize,
                          kStateIconSize);
    const SkColor color =
        IsDarkTheme() ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight;
    if (spec_.split && !state_.audible) {
      DrawSplitIcon(canvas, icon, split_grid_, color);
    } else if (state_.audible) {
      canvas->DrawImageInt(
          ui::ImageModel::FromVectorIcon(vector_icons::kVolumeUpIcon, color,
                                         kStateIconSize)
              .Rasterize(GetColorProvider()),
          icon.x(), icon.y());
    }
  }
  if (spec_.split) {
    PaintSplitFavicons(canvas);
    return;
  }
  if (favicon_->GetVisible() || throbber_->GetVisible() || letter_.empty()) {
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
  const bool hovered = GetState() == STATE_HOVERED;
  if (hovered != hovered_) {
    hovered_ = hovered;
    // Not while dragged (the row went back to normal).
    AnimateIconHover(favicon_, hovered_, 1.18f, -8);
    if (hovered_) {
      StartMetrics();
    } else {
      StopMetrics();
    }
  }
  UpdateCloseVisibility();
  SchedulePaint();
}

void SidebarTabRow::StartMetrics() {
  if (!tab() || compact_) {
    return;
  }
  // Fresh memory numbers; they come back through the tab strip model.
  if (auto* collector = TabResourceUsageCollector::Get()) {
    for (tabs::TabInterface* t : tabs()) {
      collector->ImmediatelyRefreshMetrics(t->GetContents());
    }
  }
  last_cpu_.reset();
  cpu_percent_.reset();
  if (!state_.sleeping && !state_.frozen) {
    SampleCpu();
    cpu_timer_.Start(FROM_HERE, kCpuSampleInterval, this,
                     &SidebarTabRow::SampleCpu);
  }
  UpdateMetricsText();
}

void SidebarTabRow::StopMetrics() {
  cpu_timer_.Stop();
  UpdateMetricsText();
}

void SidebarTabRow::SampleCpu() {
  // Every page of the row (two for a split) in one query.
  resource_attribution::QueryBuilder query;
  bool any = false;
  for (tabs::TabInterface* t : tabs()) {
    if (std::optional<resource_attribution::PageContext> page =
            resource_attribution::PageContext::FromWebContents(
                t->GetContents())) {
      query.AddResourceContext(*page);
      any = true;
    }
  }
  if (!any) {
    return;
  }
  query.AddResourceType(resource_attribution::ResourceType::kCPUTime)
      .QueryOnce(base::BindOnce(
          [](base::WeakPtr<SidebarTabRow> row,
             const resource_attribution::QueryResultMap& results) {
            base::TimeDelta cpu;
            base::TimeTicks time;
            for (const auto& [context, result] : results) {
              if (result.cpu_time_result) {
                cpu += result.cpu_time_result->cumulative_cpu;
                time = std::max(
                    time, result.cpu_time_result->metadata.measurement_time);
              }
            }
            if (row && !time.is_null()) {
              row->OnCpuSample(cpu, time);
            }
          },
          weak_factory_.GetWeakPtr()));
}

void SidebarTabRow::OnCpuSample(base::TimeDelta cpu, base::TimeTicks time) {
  if (last_cpu_ && time > last_cpu_time_) {
    // Share of one core, as Activity Monitor shows it.
    cpu_percent_ = static_cast<int>(
        std::lround(100.0 * (cpu - *last_cpu_) / (time - last_cpu_time_)));
  }
  last_cpu_ = cpu;
  last_cpu_time_ = time;
  UpdateMetricsText();
}

void SidebarTabRow::UpdateMetricsText() {
  const bool show = hovered_ && tab() && !compact_;
  std::u16string text;
  if (show) {
    int64_t bytes = 0;
    for (tabs::TabInterface* t : tabs()) {
      if (auto* usage = TabResourceUsageTabHelper::From(t)) {
        bytes += usage->GetMemoryUsage().InBytes();
      }
    }
    if (state_.sleeping) {
      text = Tr(u"En veille");  // Its memory is freed.
    } else if (bytes > 0) {
      text = FormatMemory(bytes);
      if (state_.frozen) {
        text = Tr(u"Gelé · $1", {text});
      } else if (cpu_percent_) {
        text += u" · " + base::NumberToString16(*cpu_percent_) + u" %";
      }
    }
  }
  if (metrics_->GetText() != text || metrics_->GetVisible() != !text.empty()) {
    metrics_->SetText(text);
    metrics_->SetVisible(!text.empty());
    InvalidateLayout();
  }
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

BroMenu::Page SidebarTabRow::MenuPage() {
  BroMenu::Page page;
  menu_folder_ids_.clear();
  tabs::TabInterface* t = tab();
  if (spec_.split) {
    page.items.push_back(CommandItem(kUnsplit, Tr(u"Séparer"), Icon::kUnsplit,
                                     shortcuts::ShortcutLabel(IDC_BRO_TOGGLE_SPLIT)));
    // Two pages only: 3 or 4 are placed by dragging.
    if (controller_->SplitTabsOf(t).size() == 2) {
      page.items.push_back(
          CommandItem(kReverseSplit, Tr(u"Inverser les pages"), Icon::kSplit));
      const bool stacked = controller_->IsSplitStacked(t);
      page.items.push_back(CommandItem(
          kToggleSplitLayout, stacked ? Tr(u"Côte à côte") : Tr(u"Empiler"),
          stacked ? Icon::kSplit : Icon::kSplitH));
    }
    page.items.push_back(CommandItem(
        kNewWindow, Tr(u"Ouvrir dans une nouvelle fenêtre"), Icon::kNewWindow,
        shortcuts::ShortcutLabel(IDC_BRO_MOVE_TO_NEW_WINDOW)));
    AddFullscreen(page);
    BroMenu::Item close =
        CommandItem(kCloseSplit, Tr(u"Fermer les pages"), Icon::kX);
    close.separator_before = true;
    page.items.push_back(std::move(close));
    AddScreens(page);
    return page;
  }

  // The mockup's tab menu.
  if (t) {
    page.items.push_back(CommandItem(kSplitRight, Tr(u"Ouvrir en split à droite"),
                                     Icon::kSplit,
                                     shortcuts::ShortcutLabel(
                                         IDC_BRO_TOGGLE_SPLIT)));
    page.items.push_back(CommandItem(kSplitBelow, Tr(u"Ouvrir en split en bas"),
                                     Icon::kSplitH));
    page.items.push_back(CommandItem(
        kNewWindow, Tr(u"Ouvrir dans une nouvelle fenêtre"), Icon::kNewWindow,
        shortcuts::ShortcutLabel(IDC_BRO_MOVE_TO_NEW_WINDOW)));
    AddFullscreen(page);
    page.items.push_back(
        state_.sleeping
            ? CommandItem(kWake, Tr(u"Réveiller l’onglet"), Icon::kReload)
            : CommandItem(kSleep, Tr(u"Geler l’onglet"), Icon::kMoon));
  }

  // Pinned sites, folders, favorites.
  const spaces::PinnedTree& pinned = controller_->active_space().pinned;
  // Every folder, nested ones named by their path ("Lecture › Romans").
  std::vector<std::pair<std::string, std::u16string>> folders;
  auto add_folders = [&](auto& self, const spaces::PinnedTree& entries,
                         const std::u16string& prefix) -> void {
    for (const spaces::PinnedEntry& entry : entries) {
      if (!entry.is_folder()) {
        continue;
      }
      const std::u16string label = prefix + base::UTF8ToUTF16(entry.title);
      folders.emplace_back(entry.id, label);
      menu_folder_ids_.push_back(entry.id);
      self(self, entry.children, label + u" › ");
    }
  };
  add_folders(add_folders, pinned, u"");
  auto folders_page = [&](std::u16string title) {
    return base::BindRepeating(
        [](base::WeakPtr<SidebarTabRow> row, std::u16string title,
           std::vector<std::pair<std::string, std::u16string>> folders) {
          BroMenu::Page page{.title = std::move(title)};
          for (size_t i = 0; row && i < folders.size(); ++i) {
            page.items.push_back(row->CommandItem(
                kFolderBase + static_cast<int>(i), folders[i].second,
                Icon::kFolder));
          }
          return page;
        },
        weak_factory_.GetWeakPtr(), std::move(title), folders);
  };
  const size_t first_pin_item = page.items.size();
  if (spaces::FindEntry(pinned, spec_.entry_id)) {
    page.items.push_back(CommandItem(kRename, Tr(u"Renommer…"), Icon::kPencil));
    page.items.push_back(CommandItem(kUnpin, Tr(u"Désépingler"), Icon::kPin));
    if (spec_.indent > 0) {
      page.items.push_back(
          CommandItem(kMoveToRoot, Tr(u"Sortir du dossier"), Icon::kFolder));
    }
    if (!folders.empty()) {
      page.items.push_back({.text = Tr(u"Déplacer vers"),
                            .icon = Icon::kFolder,
                            .trailing = u"›",
                            .page = folders_page(Tr(u"Déplacer vers"))});
    }
  } else if (t) {
    if (!spec_.split) {
      page.items.push_back(
          CommandItem(kRename, Tr(u"Renommer…"), Icon::kPencil));
    }
    page.items.push_back(CommandItem(kPin, Tr(u"Épingler"), Icon::kPin));
    if (!folders.empty()) {
      page.items.push_back({.text = Tr(u"Épingler dans"),
                            .icon = Icon::kFolder,
                            .trailing = u"›",
                            .page = folders_page(Tr(u"Épingler dans"))});
    }
  }
  if (t && !spec_.split) {
    page.items.push_back(
        CommandItem(kDuplicate, Tr(u"Dupliquer"), Icon::kPlus));
  }
  if (t) {
    page.items.push_back(
        CommandItem(kAddFavorite, Tr(u"Ajouter aux favoris"), Icon::kStar));
    // iCloud sync: the page opens on the iPhone.
    if (sync::BroSyncService* sync =
            sync::BroSyncService::ForProfile(controller_->profile())) {
      for (const sync::BroSyncService::RemoteDevice& device :
           sync->OtherDevices()) {
        if (!device.is_iphone) {
          continue;
        }
        page.items.push_back(
            {.text = Tr(u"Envoyer à $1", {device.name}),
             .icon = Icon::kNewWindow,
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
  }
  if (first_pin_item > 0 && first_pin_item < page.items.size()) {
    page.items[first_pin_item].separator_before = true;
  }
  if (t) {
    // "Oublier ce site" (forget_site.h), after a word of what it does.
    const GURL url = t->GetContents()->GetLastCommittedURL();
    bool forget_added = false;
    if (const std::string domain = ForgetSiteDomain(url); !domain.empty()) {
      BroMenu::Item forget{
          .text = Tr(u"Oublier ce site"),
          .icon = Icon::kForget,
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
              controller_->GetWeakPtr(), url, base::UTF8ToUTF16(domain))};
      forget.separator_before = true;
      page.items.push_back(std::move(forget));
      forget_added = true;
    }
    BroMenu::Item close =
        CommandItem(kCloseTab, Tr(u"Fermer l’onglet"), Icon::kX,
                    shortcuts::ShortcutLabel(IDC_CLOSE_TAB));
    // With "Oublier ce site", in its group.
    close.separator_before = !forget_added;
    page.items.push_back(std::move(close));
    AddScreens(page);
  }
  return page;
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
  if (t && command_id != kCloseTab && SpacesController::OwnerOf(t) &&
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

void SidebarTabRow::UpdateCloseVisibility() {
  // On hover only, with the metrics (mockup), the active row included; and
  // on a pinned site that is not open (−).
  const bool visible =
      !compact_ && (tab() || !spec_.entry_id.empty()) &&
      (GetState() == STATE_HOVERED || close_->GetState() == STATE_HOVERED);
  if (close_->GetVisible() != visible) {
    close_->SetVisible(visible);
    InvalidateLayout();
  }
}

void SidebarTabRow::FetchFavicon(const std::string& url) {
  FetchSiteIcon(controller_->profile(), GURL(url),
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
