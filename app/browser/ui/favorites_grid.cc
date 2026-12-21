#include "bro/browser/ui/favorites_grid.h"

#include <array>
#include <cstdint>

#include "bro/browser/ui/bro_menu.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/cancelable_task_tracker.h"
#include "bro/browser/spaces/favorites.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/site_icon.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/browser/ui/split_grid.h"
#include "cc/paint/paint_filter.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "components/keyed_service/core/service_access_type.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/compositor/layer.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/compositor/paint_recorder.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_analysis.h"
#include "ui/gfx/color_utils.h"
#include "skia/ext/image_operations.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/point_conversions.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_operations.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/view_tracker.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/button.h"
#include "url/gurl.h"

namespace bro {

namespace {

constexpr int kPadding = 10;
constexpr int kGap = 6;
constexpr int kColumns = 4;
constexpr int kCellHeight = 44;
constexpr int kCompactTileHeight = 32;
// The prototype's: 20 px icons, 40 on the large tile.
constexpr int kBigIconSize = 40;
constexpr int kIconSize = 20;
// Room around a tile's icon, in its view, for its badges (the news dot,
// the speaker).
constexpr int kIconPad = 9;

// A tile's icon, painted by the tile: a view of its own so that it can grow
// and tilt under the pointer (AnimateIconHover).
class TileIcon : public views::View {
  METADATA_HEADER(TileIcon, views::View)

 public:
  explicit TileIcon(base::RepeatingCallback<void(gfx::Canvas*)> paint)
      : paint_(std::move(paint)) {
    SetCanProcessEventsWithinSubtree(false);
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override { paint_.Run(canvas); }

 private:
  base::RepeatingCallback<void(gfx::Canvas*)> paint_;
};

BEGIN_METADATA(TileIcon)
END_METADATA

}  // namespace

// One favorite: icon (and name on the wide tile), centered, the same
// whether it is open or not; a favorite holding several tabs of its site has
// a dot per tab under its icon (up to 4: past them, 3 dots and a capsule for
// the rest), the shown one darker. Its menu's "N pages" lists them, to show
// one or drag it to another place.
class FavoriteTile : public views::Button,
                     public views::ContextMenuController {
  METADATA_HEADER(FavoriteTile, views::Button)

 public:
  FavoriteTile(SpacesController* controller, std::string favorite_id)
      : views::Button(base::BindRepeating(&FavoriteTile::OnPressed,
                                          base::Unretained(this))),
        controller_(controller),
        favorite_id_(std::move(favorite_id)) {
    set_context_menu_controller(this);
    // The hover's tint fades in and out.
    SetAnimateOnStateChange(true);
    SetAnimationDuration(base::Milliseconds(160));
    icon_view_ = AddChildView(std::make_unique<TileIcon>(base::BindRepeating(
        &FavoriteTile::PaintIcon, base::Unretained(this))));
  }

  const std::string& favorite_id() const { return favorite_id_; }
  spaces::TileSize tile_size() const { return size_; }

  void Update(bool compact) {
    compact_ = compact;
    const spaces::Favorite* favorite = Find();
    if (!favorite) {
      return;
    }
    size_ = favorite->size;
    big_ = favorite->size == spaces::TileSize::kBig && !compact;
    wide_ = favorite->size == spaces::TileSize::kWide && !compact;
    const std::vector<tabs::TabInterface*> tabs =
        controller_->SharedTabsForFavorite(favorite_id_);
    tabs::TabInterface* tab = controller_->SharedTabForFavorite(favorite_id_);
    count_ = tabs.size();
    tab_titles_.clear();
    for (tabs::TabInterface* t : tabs) {
      tab_titles_.push_back(TabUIHelper::From(t)->GetTitle());
    }
    shown_ = 0;
    const bool was_active = active_;
    active_ = false;
    for (size_t i = 0; i < tabs.size(); ++i) {
      if (controller_->IsActiveTab(tabs[i])) {
        active_ = true;
        shown_ = i;
        tab = tabs[i];
      } else if (!active_ && tabs[i] == tab) {
        shown_ = i;
      }
    }
    open_ = tab != nullptr;
    if (active_ != was_active && parent()) {
      // The grid draws the shown tile's shadow, outside the tile.
      parent()->SchedulePaint();
    }
    // One of its tabs plays sound: a speaker on its corner.
    audible_ = std::ranges::any_of(tabs, [this](tabs::TabInterface* t) {
      return controller_->StateOf(t).audible;
    });
    // One of its tabs has news: a red dot on its corner.
    news_ = std::ranges::any_of(tabs, [this](tabs::TabInterface* t) {
      return controller_->StateOf(t).news;
    });
    title_ = base::UTF8ToUTF16(favorite->title);
    // A large icon first (the 2 × 2 tile's is 80 px on a Retina screen,
    // where a favicon blurs); then the site's own: not the page's, which
    // may hold a count.
    if (ui::ImageModel large = LargeSiteIcon(
            controller_->profile(), GURL(favorite->url),
            tab ? tab->GetContents() : nullptr,
            controller_->SiteIconReadyCallback());
        !large.IsEmpty()) {
      icon_ = std::move(large);
    } else if (ui::ImageModel stable =
                   StableSiteIcon(controller_->profile(), GURL(favorite->url),
                                  controller_->SiteIconReadyCallback());
               !stable.IsEmpty()) {
      icon_ = std::move(stable);
    } else if (tab && IsSameSite(tab->GetContents()->GetLastCommittedURL(),
                                 GURL(favorite->url))) {
      // Its tab's, while it shows the site (not another one it went to).
      icon_ = TabUIHelper::From(tab)->GetFavicon();
    } else {
      // Looked up again (an import may have brought it) while there is none.
      if (history_icon_.IsEmpty() && !favicon_tracker_.HasTrackedTasks()) {
        FetchFavicon(favorite->url);
      }
      icon_ = history_icon_;
    }
    // With several pages: how to go from one to the other.
    const std::u16string tooltip =
        count_ > 1
            ? Tr(u"$1 · $2 pages", {title_, base::NumberToString16(count_)}) +
                  u"\n" +
                  (active_ ? Tr(u"Clic : page suivante · clic droit : toutes "
                                u"les pages")
                           : Tr(u"Clic droit : toutes les pages"))
        : open_ ? title_
                : Tr(u"$1 · pas encore ouvert", {title_});
    tooltip_ = tooltip;
    SetTooltipText(tooltip);
    GetViewAccessibility().SetName(tooltip);
    icon_view_->SetBoundsRect(IconViewBounds());
    icon_view_->SchedulePaint();
    SchedulePaint();
  }

  // views::Button:
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override {
    views::Button::OnBoundsChanged(previous_bounds);
    icon_view_->SetBoundsRect(IconViewBounds());
  }

  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    // The icon grows and tilts under the pointer (less on the large tile);
    // not while the tile is dragged (it went back to normal).
    const bool hovered =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (hovered != hovered_) {
      hovered_ = hovered;
      AnimateIconHover(icon_view_, hovered_, big_ ? 1.08f : 1.16f,
                       big_ ? -5 : -8);
    }
  }

  // Over a tab's dot: that tab's title (the video), else the tile's.
  void OnMouseMoved(const ui::MouseEvent& event) override {
    views::Button::OnMouseMoved(event);
    std::u16string tooltip = tooltip_;
    if (std::optional<size_t> dot = DotAt(event.location_f())) {
      tooltip = *dot < kMaxDots - 1 || count_ <= kMaxDots
                    ? tab_titles_[*dot]
                    : Tr(u"$1 autres pages · cliquez pour les voir",
                         {base::NumberToString16(count_ - (kMaxDots - 1))});
    }
    if (tooltip != GetTooltipText()) {
      SetTooltipText(tooltip);
    }
  }

  // Dragged, the tile lifts and follows the pointer among the others (the
  // order of the favorites); released, it is not a click.
  bool OnMousePressed(const ui::MouseEvent& event) override {
    press_point_ = event.location();
    reordering_ = false;
    // Middle click: closes, on release (OnMouseReleased).
    if (event.IsOnlyMiddleMouseButton()) {
      return true;
    }
    return views::Button::OnMousePressed(event);
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    auto* grid = static_cast<FavoritesGrid*>(parent());
    gfx::Point point = event.location();
    views::View::ConvertPointToTarget(this, grid, &point);
    if (!reordering_ && !compact_ && event.IsOnlyLeftMouseButton() &&
        (event.location() - press_point_).Length() > 5) {
      reordering_ = true;
      SetState(STATE_NORMAL);
      gfx::Point press = press_point_;
      views::View::ConvertPointToTarget(this, grid, &press);
      grid->BeginTileDrag(this, press);
    }
    if (!reordering_) {
      return views::Button::OnMouseDragged(event);
    }
    grid->TileDragged(point);
    return true;
  }

  void OnMouseReleased(const ui::MouseEvent& event) override {
    // Middle click, like a tab's: closes the favorite's tab it shows (on one
    // of its dots, that tab); the next one takes its place.
    if (event.IsOnlyMiddleMouseButton()) {
      if (HitTestPoint(event.location())) {
        const std::optional<size_t> dot = DotAt(event.location_f());
        controller_->CloseFavoriteTab(favorite_id_,
                                      OnCapsule(dot) ? std::nullopt : dot);
      }
      return;
    }
    if (reordering_) {
      reordering_ = false;
      static_cast<FavoritesGrid*>(parent())->EndTileDrag(/*commit=*/true);
      return;
    }
    views::Button::OnMouseReleased(event);
  }

  void OnMouseCaptureLost() override {
    if (reordering_) {
      reordering_ = false;
      static_cast<FavoritesGrid*>(parent())->EndTileDrag(/*commit=*/false);
    }
    views::Button::OnMouseCaptureLost();
  }

  // Lifted (dragged among the others): the popover's surface, as the
  // prototype's dragged button; the grid draws its shadow.
  void SetLifted(bool lifted) {
    if (lifted_ != lifted) {
      lifted_ = lifted;
      SchedulePaint();
    }
  }

  // Highlights the tile while a tab of its site is dragged over it.
  void SetDropHit(bool hit) {
    if (drop_hit_ != hit) {
      drop_hit_ = hit;
      SchedulePaint();
      if (active_ && parent()) {
        parent()->SchedulePaint();  // Its shadow.
      }
    }
  }

  void OnPaintBackground(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    // 0 → 1 as the pointer comes over (faded: SetAnimateOnStateChange).
    const double hover = GetState() == STATE_PRESSED
                             ? 1.0
                             : hover_animation().GetCurrentValue();
    SkColor fill = dark ? tokens::kHoverDark : tokens::kHoverStrongLight;
    if (active_) {
      fill = dark ? SkColorSetARGB(0x1C, 0xFF, 0xFF, 0xFF)
                  : SkColorSetARGB(0xEB, 0xFF, 0xFF, 0xFF);
    } else if (hover > 0) {
      fill = color_utils::AlphaBlend(
          dark ? tokens::kHoverStrongDark
               : SkColorSetARGB(0x22, 0x1F, 0x22, 0x27),
          fill, static_cast<float>(hover));
    }
    if (lifted_) {
      // Lighter than the tiles at rest, in both themes: it is raised.
      fill = dark ? SkColorSetRGB(0x45, 0x46, 0x4B)
                  : SkColorSetRGB(0xF9, 0xFA, 0xFB);
    }
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    const gfx::RectF bounds(GetLocalBounds());
    // Hovered or shown, the tile takes on its color: a tint, and a ring of
    // it (stronger when shown).
    if (!drop_hit_ && !lifted_ && (active_ || hover > 0)) {
      const SkColor tint = TileColor();
      const double strength = active_ ? 1.0 : hover;
      flags.setColor(fill);
      canvas->DrawRoundRect(bounds, tokens::kRadiusTile, flags);
      flags.setColor(SkColorSetA(
          tint, (active_ ? (dark ? 0x26 : 0x1A) : (dark ? 0x33 : 0x29)) *
                     strength));
      canvas->DrawRoundRect(bounds, tokens::kRadiusTile, flags);
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(1);
      flags.setColor(SkColorSetA(tint, (active_ ? 0x99 : 0x66) * strength));
      gfx::RectF ring = bounds;
      ring.Inset(0.5f);
      canvas->DrawRoundRect(ring, tokens::kRadiusTile - 0.5f, flags);
      return;
    }
    if (drop_hit_) {
      // The prototype's: the accent at 16 %, a 1.5 px ring of it inside.
      const SkColor accent = Accent();
      flags.setColor(SkColorSetA(accent, 0x29));
      canvas->DrawRoundRect(bounds, tokens::kRadiusTile, flags);
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(1.5f);
      flags.setColor(accent);
      gfx::RectF ring = bounds;
      ring.Inset(0.75f);
      canvas->DrawRoundRect(ring, tokens::kRadiusTile - 0.75f, flags);
      return;
    }
    flags.setColor(fill);
    canvas->DrawRoundRect(bounds, tokens::kRadiusTile, flags);
  }

  // The tile's color: its icon's, else the text's (a black, white or grey
  // icon, like X's or Threads', or a letter), as on the iPhone.
  SkColor TileColor() {
    if (const std::optional<SkColor> color = IconColor()) {
      return *color;
    }
    return IsDarkTheme(this) ? tokens::kTextDark : tokens::kTextLight;
  }

  // Shown (its tab is the active one): the grid draws its shadow.
  bool HasShadow() const { return active_ && !lifted_ && !drop_hit_; }

  // The icon's main color (k-means), if it has one: none for a grey, black
  // or white icon, or a tile's letter.
  std::optional<SkColor> IconColor() {
    if (icon_.IsEmpty() || !GetColorProvider()) {
      return std::nullopt;
    }
    const gfx::ImageSkia image = icon_.Rasterize(GetColorProvider());
    // Computed once per image.
    const uintptr_t backing =
        reinterpret_cast<uintptr_t>(image.GetBackingObject());
    if (backing != icon_color_of_) {
      icon_color_of_ = backing;
      icon_color_.reset();
      const SkBitmap* bitmap = image.bitmap();
      if (bitmap && !bitmap->drawsNothing()) {
        const SkColor color = color_utils::CalculateKMeanColorOfBitmap(*bitmap);
        color_utils::HSL hsl;
        color_utils::SkColorToHSL(color, &hsl);
        if (hsl.s > 0.2 && hsl.l > 0.12 && hsl.l < 0.9) {
          icon_color_ = color;
        }
      }
    }
    return icon_color_;
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    const gfx::Rect icon = IconBounds();
    const int size = icon.width();

    if (wide_) {
      const int label_width = gfx::Canvas::GetStringWidth(title_, WideFont());
      const gfx::Rect label(icon.right() + 8, 0,
                            std::max(0, std::min(label_width,
                                                 width() - 16 - size - 8)),
                            height());
      canvas->DrawStringRectWithFlags(
          title_, WideFont(),
          dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight,
          label, gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }

    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (count_ >= 1 && !compact_) {
      // A dot per open tab (one: the favorite is open, though not shown):
      // the shown one darker, in the accent when the favorite is shown.
      const std::vector<gfx::RectF> dots = DotBounds(icon);
      // Past 4 pages, the capsule stands for the 4th and after.
      const size_t shown = std::min(shown_, dots.size() - 1);
      for (size_t i = 0; i < dots.size(); ++i) {
        SkColor color = SkColorSetA(
            dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight,
            0x8C);
        if (i == shown) {
          color = active_ ? Accent()
                          : (dark ? tokens::kTextSecondaryDark
                                  : tokens::kTextSecondaryLight);
        }
        flags.setColor(color);
        canvas->DrawRoundRect(dots[i], 2, flags);
      }
    }
  }

  // The icon (in icon_view_, its size): the site's, resized once per image
  // (a large one, sharp on the 2 × 2 tile), else its letter on the accent.
  //
  // Its badges sit in gaps cut in it (the tile shows through): the news dot
  // on its top right corner, the speaker while it plays sound there too, or
  // on its bottom right one when the dot is there.
  void PaintIcon(gfx::Canvas* canvas) {
    const int icon_size = big_ ? kBigIconSize : kIconSize;
    const float right = kIconPad + icon_size - 1;
    const float dot_radius = big_ ? 4.5f : 3.5f;
    const gfx::PointF dot(right, kIconPad + 1);
    const float speaker_radius = big_ ? 9 : 7;
    const gfx::PointF speaker(
        right, news_ ? kIconPad + icon_size - 1 : kIconPad + 1);
    {
      gfx::ScopedCanvas scoped(canvas);
      if (news_) {
        ClipNewsDotGap(canvas, dot, dot_radius);
      }
      if (audible_) {
        canvas->sk_canvas()->clipPath(
            SkPath::Circle(speaker.x(), speaker.y(), speaker_radius),
            SkClipOp::kDifference, /*do_anti_alias=*/true);
      }
      canvas->Translate(gfx::Vector2d(kIconPad, kIconPad));
      PaintIconImage(canvas, gfx::Size(icon_size, icon_size));
    }
    if (news_) {
      PaintNewsDot(canvas, dot, IsDarkTheme(this), dot_radius);
    }
    if (audible_) {
      const float glyph = speaker_radius * 2 * 0.75f;
      bro::PaintIcon(canvas, Icon::kVolume,
                     gfx::RectF(speaker.x() - glyph / 2,
                                speaker.y() - glyph / 2, glyph, glyph),
                     Accent());
    }
  }

  void PaintIconImage(gfx::Canvas* canvas, const gfx::Size& size) {
    if (!icon_.IsEmpty()) {
      const gfx::ImageSkia image = icon_.Rasterize(GetColorProvider());
      const uintptr_t backing =
          reinterpret_cast<uintptr_t>(image.GetBackingObject());
      if (backing != sized_icon_of_ || sized_icon_.size() != size) {
        sized_icon_of_ = backing;
        sized_icon_ = gfx::ImageSkiaOperations::CreateResizedImage(
            image, skia::ImageOperations::RESIZE_BEST, size);
      }
      canvas->DrawImageInt(sized_icon_, 0, 0);
      return;
    }
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetA(Accent(), 0x99));
    const gfx::Rect bounds(size);
    canvas->DrawRoundRect(gfx::RectF(bounds), tokens::kRadiusFavicon, flags);
    canvas->DrawStringRectWithFlags(
        title_.empty() ? u"·" : title_.substr(0, 1),
        gfx::FontList().DeriveWithSizeDelta(big_ ? 2 : -2).DeriveWithWeight(
            gfx::Font::Weight::SEMIBOLD),
        SK_ColorWHITE, bounds, gfx::Canvas::TEXT_ALIGN_CENTER);
  }

  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override {
    BroMenu::ShowAt(
        this, point,
        base::BindRepeating(&FavoriteTile::MenuPage, controller_->GetWeakPtr(),
                            favorite_id_),
        spaces::AccentColor(controller_->active_space().hue));
  }

 private:
  // The favorite's pages, in their order: a click shows one, a drag moves
  // it.
  static BroMenu::PageFactory PagesPage(
      base::WeakPtr<SpacesController> controller,
      std::string id) {
    return base::BindRepeating(
        [](base::WeakPtr<SpacesController> controller, std::string id) {
          BroMenu::Page page;
          if (!controller) {
            return page;
          }
          const std::vector<tabs::TabInterface*> tabs =
              controller->SharedTabsForFavorite(id);
          page.title = Tr(u"Pages");
          page.text = Tr(u"Glissez une page pour changer l’ordre.");
          tabs::TabInterface* shown = controller->SharedTabForFavorite(id);
          for (size_t i = 0; i < tabs.size(); ++i) {
            TabUIHelper* helper = TabUIHelper::From(tabs[i]);
            page.items.push_back(
                {.text = helper->GetTitle(),
                 .image = helper->GetFavicon(),
                 .trailing = tabs[i] == shown ? u"✓" : u"",
                 .run = base::BindRepeating(
                     &SpacesController::ShowFavoriteTab, controller, id, i),
                 .move = base::BindRepeating(
                     &SpacesController::MoveFavoriteTab, controller, id, i)});
          }
          return page;
        },
        std::move(controller), std::move(id));
  }

  // The mockup's tile menu (sizes), then Bro's own items.
  static BroMenu::Page MenuPage(base::WeakPtr<SpacesController> controller,
                                std::string id) {
    BroMenu::Page page;
    if (!controller) {
      return page;
    }
    auto favorite = std::ranges::find(controller->favorites(), id,
                                      &spaces::Favorite::id);
    if (favorite == controller->favorites().end()) {
      return page;
    }
    auto size_item = [&](std::u16string text, Icon icon,
                         spaces::TileSize size) {
      return BroMenu::Item{
          .text = std::move(text),
          .icon = icon,
          .trailing = favorite->size == size ? u"✓" : u"",
          .run = base::BindRepeating(&SpacesController::SetFavoriteSize,
                                     controller, id, size)};
    };
    // A favorite holding several tabs: its pages (a sub-page), then the
    // prototype's group items.
    const size_t count = controller->SharedTabsForFavorite(id).size();
    if (count > 1) {
      page.items.push_back(
          {.text = Tr(u"$1 pages", {base::NumberToString16(count)}),
           .icon = Icon::kFilterAll,
           .trailing = u"›",
           .page = PagesPage(controller, id)});
      auto run = [&](void (SpacesController::*method)(const std::string&)) {
        return base::BindRepeating(method, controller, id);
      };
      page.items.push_back(
          {.text = count > kMaxSplitPages
                       ? Tr(u"Afficher les $1 premières côte à côte",
                            {base::NumberToString16(kMaxSplitPages)})
                       : Tr(u"Afficher les $1 côte à côte",
                            {base::NumberToString16(count)}),
           .icon = Icon::kTileSmall,
           .run = run(&SpacesController::SplitFavorite)});
      page.items.push_back({.text = Tr(u"Dégrouper les onglets"),
                            .icon = Icon::kFolder,
                            .run = run(&SpacesController::UngroupFavorite)});
      page.items.push_back(
          {.text = Tr(u"Fermer les onglets en veille"),
           .icon = Icon::kMoon,
           .run = run(&SpacesController::CloseSleepingFavoriteTabs)});
      page.items.push_back(
          {.text = Tr(u"Fermer les $1 autres onglets",
                      {base::NumberToString16(count - 1)}),
           .icon = Icon::kX,
           .run = run(&SpacesController::CloseOtherFavoriteTabs)});
    }
    page.items.push_back(size_item(Tr(u"Taille normale"), Icon::kTileSmall,
                                   spaces::TileSize::kNormal));
    if (count > 1) {
      page.items.back().separator_before = true;
    }
    page.items.push_back(size_item(Tr(u"Large · 2 × 1"), Icon::kTileWide,
                                   spaces::TileSize::kWide));
    page.items.push_back(size_item(Tr(u"Grande · 2 × 2"), Icon::kTileBig,
                                   spaces::TileSize::kBig));
    page.items.push_back(
        {.text = Tr(u"Retirer des favoris"),
         .icon = Icon::kStar,
         .run = base::BindRepeating(&SpacesController::RemoveFavorite,
                                    controller, id),
         .separator_before = true});
    if (controller->SharedTabForFavorite(id)) {
      page.items.push_back(
          {.text = Tr(u"Fermer l’onglet"),
           .icon = Icon::kX,
           .run = base::BindRepeating(
               [](base::WeakPtr<SpacesController> c, std::string id) {
                 if (tabs::TabInterface* tab =
                         c ? c->SharedTabForFavorite(id) : nullptr) {
                   c->CloseTab(tab);
                 }
               },
               controller, id)});
    }
    return page;
  }

  static gfx::FontList WideFont() {
    return gfx::FontList().DeriveWithSizeDelta(-1);
  }

  SkColor Accent() const {
    return spaces::AccentColor(controller_->active_space().hue);
  }

  // The icon: centered, open or not, so that it never moves when a page
  // opens or joins it (the dots come under it); on the wide tile, followed
  // by the name.
  // icon_view_: the icon, with room for the news dot.
  gfx::Rect IconViewBounds() const {
    gfx::Rect bounds = IconBounds();
    bounds.Outset(kIconPad);
    return bounds;
  }

  gfx::Rect IconBounds() const {
    const int size = big_ ? kBigIconSize : kIconSize;
    const int y = (height() - size) / 2;
    int x = (width() - size) / 2;
    if (wide_) {
      const int row = std::min(
          width() - 16,
          size + 8 + gfx::Canvas::GetStringWidth(title_, WideFont()));
      x = (width() - row) / 2;
    }
    return gfx::Rect(x, y, size, size);
  }

  // The tabs' dots under the icon (5 px below it, 7 on the large tile):
  // round, 4 × 4, 3 px apart; the shown one is told by its color. Past 4
  // pages, 3 dots then a capsule (11 × 4) for the others. Their clickable
  // cells are 4 px taller each way.
  static constexpr size_t kMaxDots = 4;
  static constexpr float kCapsuleWidth = 11;

  std::vector<gfx::RectF> DotBounds(const gfx::Rect& icon) const {
    const size_t slots = std::min(count_, kMaxDots);
    const bool capsule = count_ > kMaxDots;
    const float total =
        slots * 7.0f - 3 + (capsule ? kCapsuleWidth - 4 : 0);
    float x = width() / 2.0f - total / 2;
    const float y = icon.bottom() + (big_ ? 7 : 5);
    std::vector<gfx::RectF> dots;
    for (size_t i = 0; i < slots; ++i) {
      const float w = capsule && i == slots - 1 ? kCapsuleWidth : 4;
      dots.emplace_back(x, y, w, 4);
      x += w + 3;
    }
    return dots;
  }

  // The dot at `point` (the capsule is the last), when the favorite has
  // several pages.
  std::optional<size_t> DotAt(const gfx::PointF& point) const {
    if (count_ < 2 || compact_) {
      return std::nullopt;
    }
    const std::vector<gfx::RectF> dots = DotBounds(IconBounds());
    for (size_t i = 0; i < dots.size(); ++i) {
      gfx::RectF cell = dots[i];
      cell.Outset(gfx::OutsetsF::VH(4, 1.5f));
      if (cell.Contains(point)) {
        return i;
      }
    }
    return std::nullopt;
  }

  bool OnCapsule(std::optional<size_t> dot) const {
    return dot && count_ > kMaxDots && *dot == kMaxDots - 1;
  }

  void OnPressed(const ui::Event& event) {
    if (event.IsLocatedEvent()) {
      const gfx::PointF point = event.AsLocatedEvent()->location_f();
      const std::optional<size_t> dot = DotAt(point);
      if (OnCapsule(dot)) {
        // The capsule: every page, the tile's menu open on them.
        ShowContextMenu(gfx::ToRoundedPoint(point) +
                            GetBoundsInScreen().OffsetFromOrigin(),
                        ui::mojom::MenuSourceType::kMouse);
        BroMenu::OpenPage(PagesPage(controller_->GetWeakPtr(), favorite_id_));
        return;
      }
      if (dot) {
        controller_->ShowFavoriteTab(favorite_id_, *dot);
        return;
      }
    }
    controller_->OpenFavorite(favorite_id_);
  }

  const spaces::Favorite* Find() const {
    for (const spaces::Favorite& favorite : controller_->favorites()) {
      if (favorite.id == favorite_id_) {
        return &favorite;
      }
    }
    return nullptr;
  }

  void FetchFavicon(const std::string& url) {
    FetchSiteIcon(controller_->profile(), GURL(url),
                  base::BindOnce(
                      [](FavoriteTile* tile, ui::ImageModel icon) {
                        if (icon.IsEmpty()) {
                          return;
                        }
                        tile->history_icon_ = std::move(icon);
                        // Shown unless a better one came meanwhile.
                        tile->Update(tile->compact_);
                      },
                      base::Unretained(this)),
                  &favicon_tracker_);
  }

  const raw_ptr<SpacesController> controller_;
  const std::string favorite_id_;
  raw_ptr<views::View> icon_view_ = nullptr;
  bool hovered_ = false;
  // PaintIcon()'s image at the icon's size, and the image it is of.
  gfx::ImageSkia sized_icon_;
  uintptr_t sized_icon_of_ = 0;
  spaces::TileSize size_ = spaces::TileSize::kNormal;
  bool big_ = false;
  bool wide_ = false;
  bool compact_ = false;
  bool open_ = false;
  bool active_ = false;
  bool audible_ = false;
  bool news_ = false;
  bool drop_hit_ = false;
  size_t count_ = 0;
  size_t shown_ = 0;
  gfx::Point press_point_;
  bool reordering_ = false;
  bool lifted_ = false;
  std::vector<std::u16string> tab_titles_;
  std::u16string tooltip_;
  std::u16string title_;
  ui::ImageModel icon_;
  // IconColor(), and the image it is of.
  uintptr_t icon_color_of_ = 0;
  std::optional<SkColor> icon_color_;
  ui::ImageModel history_icon_;
  base::CancelableTaskTracker favicon_tracker_;
};

BEGIN_METADATA(FavoriteTile)
END_METADATA

FavoritesGrid::FavoritesGrid(SpacesController* controller)
    : controller_(controller) {}

FavoritesGrid::~FavoritesGrid() = default;

void FavoritesGrid::Update(bool compact) {
  std::vector<std::string> ids;
  for (const spaces::Favorite& favorite : controller_->favorites()) {
    ids.push_back(favorite.id);
  }
  std::vector<std::string> sorted_ids = ids;
  std::vector<std::string> sorted_tiles = tile_ids_;
  std::ranges::sort(sorted_ids);
  std::ranges::sort(sorted_tiles);
  if (ids != tile_ids_ && sorted_ids == sorted_tiles) {
    // Moved: the tiles keep their views (one may be under a drag).
    for (size_t i = 0; i < ids.size(); ++i) {
      for (views::View* child : children()) {
        if (static_cast<FavoriteTile*>(child)->favorite_id() == ids[i]) {
          ReorderChildView(child, i);
          break;
        }
      }
    }
    tile_ids_ = std::move(ids);
  } else if (ids != tile_ids_) {
    dragged_ = nullptr;
    drag_order_.clear();
    RemoveAllChildViews();
    for (const std::string& id : ids) {
      AddChildView(std::make_unique<FavoriteTile>(controller_.get(), id));
    }
    tile_ids_ = std::move(ids);
    PreferredSizeChanged();
  }
  if (compact_ != compact) {
    compact_ = compact;
    PreferredSizeChanged();
  }
  for (views::View* tile : children()) {
    static_cast<FavoriteTile*>(tile)->Update(compact);
  }
  InvalidateLayout();
}

std::string FavoritesGrid::FavoriteAt(const gfx::Point& screen_point,
                                      bool middle) const {
  for (views::View* child : children()) {
    gfx::Point point = screen_point;
    views::View::ConvertPointFromScreen(child, &point);
    gfx::Rect area = child->GetLocalBounds();
    if (middle && !compact_) {
      area.Inset(gfx::Insets::VH(0, std::min(area.width() / 4, 14)));
    }
    if (area.Contains(point)) {
      return static_cast<FavoriteTile*>(child)->favorite_id();
    }
  }
  return std::string();
}

views::View* FavoritesGrid::TileFor(const std::string& id) const {
  for (views::View* child : children()) {
    if (static_cast<FavoriteTile*>(child)->favorite_id() == id) {
      return child;
    }
  }
  return nullptr;
}

void FavoritesGrid::SetDropHit(const std::string& id) {
  for (views::View* child : children()) {
    auto* tile = static_cast<FavoriteTile*>(child);
    tile->SetDropHit(!id.empty() && tile->favorite_id() == id);
  }
}

std::vector<views::View*> FavoritesGrid::ShownOrder() const {
  if (dragged_) {
    return std::vector<views::View*>(drag_order_.begin(), drag_order_.end());
  }
  return std::vector<views::View*>(children().begin(), children().end());
}

// static
std::vector<spaces::TileSize> FavoritesGrid::SizesOf(
    const std::vector<views::View*>& tiles) {
  std::vector<spaces::TileSize> sizes;
  for (views::View* tile : tiles) {
    sizes.push_back(static_cast<FavoriteTile*>(tile)->tile_size());
  }
  return sizes;
}

std::vector<gfx::Rect> FavoritesGrid::TileBounds(
    int width,
    const std::vector<spaces::TileSize>& sizes) const {
  const size_t count = sizes.size();
  std::vector<gfx::Rect> bounds;
  if (compact_) {
    for (size_t i = 0; i < count; ++i) {
      bounds.emplace_back(kPadding, static_cast<int>(i) *
                                        (kCompactTileHeight + 4),
                          std::max(0, width - 2 * kPadding),
                          kCompactTileHeight);
    }
    return bounds;
  }
  const int cell =
      std::max(0, (width - 2 * kPadding - (kColumns - 1) * kGap) / kColumns);
  auto at = [&](int col, int row, int cols, int rows) {
    return gfx::Rect(kPadding + col * (cell + kGap), row * (kCellHeight + kGap),
                     cols * cell + (cols - 1) * kGap,
                     rows * kCellHeight + (rows - 1) * kGap);
  };
  // CSS grid auto-placement, as in the mockup: each tile goes to the first
  // free place at or after the previous one's.
  std::vector<std::array<bool, kColumns>> used;
  auto fits = [&](int col, int row, int cols, int rows) {
    if (col + cols > kColumns) {
      return false;
    }
    for (int r = row; r < row + rows; ++r) {
      for (int c = col; c < col + cols; ++c) {
        if (r < static_cast<int>(used.size()) && used[r][c]) {
          return false;
        }
      }
    }
    return true;
  };
  int cursor_row = 0;
  int cursor_col = 0;
  for (size_t i = 0; i < count; ++i) {
    const spaces::TileSize size = sizes[i];
    const int cols = size == spaces::TileSize::kNormal ? 1 : 2;
    const int rows = size == spaces::TileSize::kBig ? 2 : 1;
    int row = cursor_row;
    int col = cursor_col;
    while (!fits(col, row, cols, rows)) {
      if (++col >= kColumns) {
        col = 0;
        ++row;
      }
    }
    while (static_cast<int>(used.size()) < row + rows) {
      used.push_back({});
    }
    for (int r = row; r < row + rows; ++r) {
      for (int c = col; c < col + cols; ++c) {
        used[r][c] = true;
      }
    }
    bounds.push_back(at(col, row, cols, rows));
    cursor_row = row;
    cursor_col = col + cols;
  }
  return bounds;
}

gfx::Size FavoritesGrid::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  const int width = available_size.width().value_or(256);
  const std::vector<gfx::Rect> bounds =
      TileBounds(width, SizesOf(ShownOrder()));
  int bottom = 0;
  for (const gfx::Rect& rect : bounds) {
    bottom = std::max(bottom, rect.bottom());
  }
  if (bounds.empty()) {
    // The drop place of a dragged tab: a tile's height.
    return gfx::Size(width, drag_active_ && !compact_ ? kCellHeight + 8 : 0);
  }
  return gfx::Size(width, bottom + 10);
}

void FavoritesGrid::SetDragActive(bool active) {
  if (drag_active_ != active) {
    drag_active_ = active;
    if (children().empty()) {
      PreferredSizeChanged();
    }
    SchedulePaint();
  }
}

size_t FavoritesGrid::InsertIndexAt(const gfx::Point& screen_point) const {
  gfx::Point point = screen_point;
  views::View::ConvertPointFromScreen(this, &point);
  size_t best = children().size();
  int best_distance = std::numeric_limits<int>::max();
  for (size_t i = 0; i < children().size(); ++i) {
    const gfx::Rect bounds = children()[i]->bounds();
    const int distance = bounds.ManhattanDistanceToPoint(point);
    if (distance < best_distance) {
      best_distance = distance;
      best = point.x() > bounds.CenterPoint().x() ? i + 1 : i;
    }
  }
  return best;
}

void FavoritesGrid::SetDropInsert(std::optional<size_t> index) {
  if (drop_insert_ != index) {
    drop_insert_ = index;
    SchedulePaint();
  }
}

void FavoritesGrid::BeginTileDrag(views::View* tile, const gfx::Point& point) {
  if (dragged_) {
    return;
  }
  dragged_ = tile;
  drag_order_.assign(children().begin(), children().end());
  drag_point_ = point;
  grab_offset_ = point - tile->origin();
  // Its own layer: it floats over the others, moved by a transform.
  tile->SetPaintToLayer();
  tile->layer()->SetFillsBoundsOpaquely(false);
  static_cast<FavoriteTile*>(tile)->SetLifted(true);
  UpdateDraggedTransform();
  SchedulePaint();
}

void FavoritesGrid::TileDragged(const gfx::Point& point) {
  if (!dragged_) {
    return;
  }
  drag_point_ = point;
  // The place it would take: that of the tile under the pointer (its middle
  // half, so that a move doesn't flicker back and forth), kept only if the
  // pointer is then over its new place (tiles of other sizes reflow).
  const std::vector<gfx::Rect> slots = TileBounds(width(), SizesOf(ShownOrder()));
  const auto from = std::ranges::find(drag_order_, dragged_.get());
  const size_t from_index = static_cast<size_t>(from - drag_order_.begin());
  std::optional<size_t> to;
  for (size_t i = 0; i < slots.size(); ++i) {
    gfx::Rect inner = slots[i];
    inner.Inset(gfx::Insets::VH(inner.height() / 4, inner.width() / 4));
    if (i != from_index && inner.Contains(point)) {
      to = i;
    }
  }
  if (!to && !slots.empty() && from_index + 1 != slots.size() &&
      point.y() > slots.back().y() &&
      (point.y() > slots.back().bottom() || point.x() > slots.back().right())) {
    to = slots.size() - 1;  // After the last one.
  }
  if (to) {
    std::vector<raw_ptr<views::View, VectorExperimental>> order = drag_order_;
    order.erase(order.begin() + from_index);
    order.insert(order.begin() + *to, dragged_.get());
    std::vector<views::View*> shown(order.begin(), order.end());
    gfx::Rect place = TileBounds(width(), SizesOf(shown))[*to];
    place.Outset(gfx::Outsets::VH(place.height() / 4 + kGap,
                                  place.width() / 4 + kGap));
    if (place.Contains(point) || *to == slots.size() - 1) {
      drag_order_ = std::move(order);
      InvalidateLayout();
    }
  }
  UpdateDraggedTransform();
  SchedulePaint();
}

void FavoritesGrid::EndTileDrag(bool commit) {
  if (!dragged_) {
    return;
  }
  views::View* tile = dragged_;
  const std::string id = static_cast<FavoriteTile*>(tile)->favorite_id();
  const size_t index = static_cast<size_t>(
      std::ranges::find(drag_order_, dragged_.get()) - drag_order_.begin());
  dragged_ = nullptr;
  drag_order_.clear();
  static_cast<FavoriteTile*>(tile)->SetLifted(false);
  // Settles into its place.
  views::AnimationBuilder()
      .OnEnded(base::BindOnce(
          [](std::unique_ptr<views::ViewTracker> tracker) {
            if (views::View* view = tracker->view()) {
              view->DestroyLayer();
            }
          },
          std::make_unique<views::ViewTracker>(tile)))
      .OnAborted(base::BindOnce(
          [](std::unique_ptr<views::ViewTracker> tracker) {
            if (views::View* view = tracker->view()) {
              view->DestroyLayer();
            }
          },
          std::make_unique<views::ViewTracker>(tile)))
      .Once()
      .SetDuration(base::Milliseconds(180))
      .SetTransform(tile, gfx::Transform(), gfx::Tween::EASE_OUT);
  SchedulePaint();
  if (commit) {
    // May rebuild the sidebar: last thing done here.
    controller_->MoveFavorite(id, index);
  } else {
    InvalidateLayout();
  }
}

void FavoritesGrid::UpdateDraggedTransform() {
  if (!dragged_ || !dragged_->layer()) {
    return;
  }
  // Lifted: 4 % larger, under the pointer where it was grabbed.
  const gfx::Vector2d offset =
      drag_point_ - grab_offset_ - dragged_->origin();
  const gfx::PointF center(dragged_->width() / 2.0f,
                           dragged_->height() / 2.0f);
  gfx::Transform transform;
  transform.Translate(offset.x() + center.x(), offset.y() + center.y());
  transform.Scale(1.04f, 1.04f);
  transform.Translate(-center.x(), -center.y());
  dragged_->layer()->SetTransform(transform);
}

void FavoritesGrid::OnPaint(gfx::Canvas* canvas) {
  if (!drag_active_ || compact_ || !children().empty()) {
    return;
  }
  // No favorite yet: where to drop a tab, a tile tinted when it is the
  // target.
  const SkColor accent = spaces::AccentColor(controller_->active_space().hue);
  const bool dark = IsDarkTheme(this);
  const gfx::RectF box(kPadding, 0, width() - 2 * kPadding, kCellHeight);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(drop_insert_ ? SkColorSetA(accent, 0x29)
                              : (dark ? tokens::kHoverDark
                                      : tokens::kHoverStrongLight));
  canvas->DrawRoundRect(box, tokens::kRadiusTile, flags);
  if (drop_insert_) {
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1.5f);
    flags.setColor(accent);
    gfx::RectF ring = box;
    ring.Inset(0.75f);
    canvas->DrawRoundRect(ring, tokens::kRadiusTile - 0.75f, flags);
  }
  canvas->DrawStringRectWithFlags(
      Tr(u"Déposer ici pour ajouter aux favoris"),
      gfx::FontList().DeriveWithSizeDelta(-1),
      drop_insert_ ? accent
                   : (dark ? tokens::kTextTertiaryDark
                           : tokens::kTextTertiaryLight),
      gfx::ToEnclosingRect(box), gfx::Canvas::TEXT_ALIGN_CENTER);
}

void FavoritesGrid::PaintChildren(const views::PaintInfo& info) {
  if (!compact_) {
    // The shown tile's shadow, in its color (the iPhone's: 18 %, 7 pt of
    // blur, 4 pt down), under the tiles.
    ui::PaintRecorder recorder(info.context(), size());
    for (views::View* child : children()) {
      auto* tile = static_cast<FavoriteTile*>(child);
      if (child == dragged_ || !child->GetVisible() || !tile->HasShadow()) {
        continue;
      }
      gfx::RectF place(child->bounds());
      place.Offset(0, 4);
      cc::PaintFlags shadow;
      shadow.setAntiAlias(true);
      shadow.setColor(SkColorSetA(tile->TileColor(), 0x2E));
      shadow.setImageFilter(sk_make_sp<cc::BlurPaintFilter>(
          4, 4, SkTileMode::kDecal, nullptr));
      recorder.canvas()->DrawRoundRect(place, tokens::kRadiusTile, shadow);
    }
  }
  if (dragged_) {
    // Where the dragged tile would go (the prototype's drop target: the
    // accent at 16 %, a 1.5 px ring), and its shadow under it (its own
    // layer is over this).
    ui::PaintRecorder recorder(info.context(), size());
    gfx::Canvas* canvas = recorder.canvas();
    const SkColor accent = spaces::AccentColor(controller_->active_space().hue);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    const gfx::RectF place(dragged_->bounds());
    flags.setColor(SkColorSetA(accent, 0x29));
    canvas->DrawRoundRect(place, tokens::kRadiusTile, flags);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1.5f);
    flags.setColor(accent);
    gfx::RectF ring = place;
    ring.Inset(0.75f);
    canvas->DrawRoundRect(ring, tokens::kRadiusTile - 0.75f, flags);
  }
  views::View::PaintChildren(info);
  if (dragged_) {
    // 0 10px 24px rgba(0,0,0,.45) (the prototype's dragged button), softer
    // in light.
    ui::PaintRecorder recorder(info.context(), size());
    gfx::RectF lifted(dragged_->bounds());
    lifted.Offset(gfx::Vector2dF(drag_point_ - grab_offset_ -
                                 dragged_->origin()));
    lifted.Outset(gfx::OutsetsF::VH(dragged_->height() * 0.02f,
                                    dragged_->width() * 0.02f));
    lifted.Offset(0, 8);
    cc::PaintFlags shadow;
    shadow.setAntiAlias(true);
    shadow.setColor(SkColorSetA(SK_ColorBLACK, IsDarkTheme(this) ? 0x73 : 0x38));
    shadow.setImageFilter(sk_make_sp<cc::BlurPaintFilter>(
        10, 10, SkTileMode::kDecal, nullptr));
    recorder.canvas()->DrawRoundRect(lifted, tokens::kRadiusTile, shadow);
  }
  if (!drop_insert_ || children().empty()) {
    return;
  }
  // The insertion bar: 2 px, the accent, in the gap before the tile (after
  // the last one).
  const size_t index = std::min(*drop_insert_, children().size());
  const gfx::Rect tile = index < children().size()
                             ? children()[index]->bounds()
                             : children().back()->bounds();
  const float x = index < children().size() ? tile.x() - kGap / 2.0f
                                            : tile.right() + kGap / 2.0f;
  ui::PaintRecorder recorder(info.context(), size());
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(spaces::AccentColor(controller_->active_space().hue));
  recorder.canvas()->DrawRoundRect(
      gfx::RectF(x - 1, tile.y() + 4, 2, tile.height() - 8), 1, flags);
}

void FavoritesGrid::Layout(PassKey) {
  const std::vector<views::View*> order = ShownOrder();
  const std::vector<gfx::Rect> bounds = TileBounds(width(), SizesOf(order));
  for (size_t i = 0; i < order.size(); ++i) {
    views::View* tile = order[i];
    if (tile == dragged_) {
      tile->SetBoundsRect(bounds[i]);
      UpdateDraggedTransform();
    } else if ((dragged_ || bounds_animator_.IsAnimating(tile)) &&
               tile->bounds() != bounds[i] && !tile->bounds().IsEmpty()) {
      // The others slide to make room.
      bounds_animator_.AnimateViewTo(tile, bounds[i]);
    } else if (!bounds_animator_.IsAnimating(tile)) {
      tile->SetBoundsRect(bounds[i]);
    }
  }
}

BEGIN_METADATA(FavoritesGrid)
END_METADATA

}  // namespace bro
