#include "bro/browser/ui/sidebar_view.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string_view>

#include "base/auto_reset.h"
#include "base/command_line.h"
#include "base/containers/fixed_flat_map.h"
#include "base/files/file_path.h"
#include "base/i18n/break_iterator.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "bro/browser/spaces/archive.h"
#include "bro/browser/spaces/pinned_entries.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/sync/bro_sync_service.h"
#include "bro/browser/ui/adblock_settings.h"
#include "bro/browser/ui/adblock_shield.h"
#include "bro/browser/ui/apple_ai.h"
#include "bro/browser/ui/auto_pip.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_menu.h"
#include "bro/browser/ui/bro_settings.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/capture.h"
#include "bro/browser/ui/command_bar.h"
#include "bro/browser/ui/command_bar_hook.h"
#include "bro/browser/ui/dev_events.h"
#include "bro/browser/ui/dev_snapshot.h"
#include "bro/browser/ui/downloads_button.h"
#include "bro/browser/ui/drag_ghost.h"
#include "bro/browser/ui/drop_zone_overlay.h"
#include "bro/browser/ui/favorites_grid.h"
#include "bro/browser/ui/focus_ui.h"
#include "bro/browser/ui/invites.h"
#include "bro/browser/ui/layouts.h"
#include "bro/browser/ui/library_panel.h"
#include "bro/browser/ui/little_bro.h"
#include "bro/browser/ui/lookout.h"
#include "bro/browser/ui/lookout_hook.h"
#include "bro/browser/ui/mcp_server.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/onboarding.h"
#include "bro/browser/ui/page_bar.h"
#include "bro/browser/ui/page_summary.h"
#include "bro/browser/ui/pip_dock.h"
#include "bro/browser/ui/pip_hook.h"
#include "bro/browser/ui/reader_mode.h"
#include "bro/browser/ui/screen_preview.h"
#include "bro/browser/ui/shelf.h"
#include "bro/browser/ui/shortcut_actions.h"
#include "bro/browser/ui/sidebar_header.h"
#include "bro/browser/ui/sidebar_hide.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/sidebar_state.h"
#include "bro/browser/ui/sidebar_tab_row.h"
#include "bro/browser/ui/space_search_hook.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/browser/ui/tips.h"
#include "bro/browser/ui/update_checker.h"
#include "bro/browser/ui/update_notice.h"
#include "bro/browser/ui/vector_icons/vector_icons.h"
#include "bro/browser/ui/video_pip.h"
#include "bro/browser/ui/webkit_hosts.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/picture_in_picture/picture_in_picture_window_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/toolbar/toolbar_actions_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/overlay/video_overlay_window_views.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/picture_in_picture_window_controller.h"
#include "content/public/browser/video_picture_in_picture_window_controller.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "ui/base/emoji/emoji_panel_helper.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/events/event_handler.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/background.h"
#include "ui/views/cascading_property.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_controller.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/scrollbar/scroll_bar.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

// Where extensions are found (the empty row's button, the grid's menu).
constexpr char kChromeWebStoreUrl[] = "https://chromewebstore.google.com/";
constexpr int kSpaceBarHeight = 44;  // The mockup's bottom bar.
constexpr int kPillSize = 10;
constexpr int kPillHitSize = 26;  // The mockup's: 28 px apart.
constexpr base::TimeDelta kSlideDuration = base::Milliseconds(180);
// The rows' own movements: no farther than this, and at most so many new at
// once (a folder opened).
constexpr int kRowsFarthest = 160;
constexpr int kRowsMostNew = 40;

// A Space's pastille in the bottom bar: a dot in its accent color (or the
// Space's icon or emoji), ringed when the Space is active. Dragged sideways,
// it moves the Space; right-clicked, it shows the Space's menu.
class SpacePill : public views::Button, public views::ContextMenuController {
  METADATA_HEADER(SpacePill, views::Button)

 public:
  // Drag: the pointer's x in the bar, then the end (committed or not).
  struct DragCallbacks {
    base::RepeatingCallback<void(SpacePill*, int)> move;
    base::RepeatingCallback<void(SpacePill*, bool)> end;
  };

  // `audible`: one of its tabs plays sound; `news`: one of its tabs has
  // news (TabState::news). Shown for another Space only: the shown one's
  // tabs say it themselves.
  SpacePill(PressedCallback callback,
            const spaces::Space& space,
            bool active,
            bool audible,
            bool news,
            DragCallbacks drag,
            base::RepeatingCallback<void(SpacePill*)> show_menu)
      : views::Button(std::move(callback)),
        space_id_(space.id),
        accent_(spaces::AccentColor(space.hue)),
        icon_(SpaceIconFromName(space.icon)),
        emoji_(SpaceEmoji(space.icon)),
        active_(active),
        audible_(audible && !active),
        news_(news && !active),
        drag_(std::move(drag)),
        show_menu_(std::move(show_menu)) {
    set_context_menu_controller(this);
    const std::u16string name =
        audible_ ? Tr(u"$1 · son en cours", {base::UTF8ToUTF16(space.name)})
        : news_  ? Tr(u"$1 · nouveautés", {base::UTF8ToUTF16(space.name)})
                 : base::UTF8ToUTF16(space.name);
    SetTooltipText(name);
    SetAccessibleName(name);
    SetPreferredSize(gfx::Size(kPillHitSize, kPillHitSize));
  }

  const std::string& space_id() const { return space_id_; }

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override {
    show_menu_.Run(this);
  }

  // A tab dragged over it would go into this Space: an accent tint behind.
  void SetDropHighlight(bool on) {
    if (drop_highlight_ != on) {
      drop_highlight_ = on;
      SchedulePaint();
    }
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    PaintPill(canvas);
    if (news_ && !dragging_) {
      // News in this Space: the notification dot, on the pastille's top
      // right.
      const gfx::PointF center = gfx::RectF(GetLocalBounds()).CenterPoint();
      PaintNewsDot(canvas, gfx::PointF(center.x() + 6, center.y() - 6),
                   IsDarkTheme(this), 3);
    }
  }

  void PaintPill(gfx::Canvas* canvas) {
    const gfx::PointF center = gfx::RectF(GetLocalBounds()).CenterPoint();
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (drop_highlight_) {
      flags.setColor(SkColorSetA(accent_, 0x33));
      canvas->DrawCircle(center, std::min(width(), height()) / 2.0f, flags);
    }
    flags.setColor(accent_);
    if (audible_ && !dragging_) {
      // Sound from this Space: a speaker in its color instead of its dot.
      PaintIcon(canvas, Icon::kVolume,
                gfx::RectF(center.x() - 7, center.y() - 7, 14, 14),
                SkColorSetA(accent_,
                            GetState() == STATE_HOVERED ? 0xFF : 0xD9));
      return;
    }
    if (icon_ || !emoji_.empty()) {
      // The icon (14 px) in an accent ring when active, faded otherwise, as
      // the dots; an emoji without a ring, in its colors when active, in
      // grey otherwise.
      const bool on = active_ || dragging_;
      if (on && emoji_.empty()) {
        flags.setStyle(cc::PaintFlags::kStroke_Style);
        flags.setStrokeWidth(1.5f);
        canvas->DrawCircle(center, std::min(11.5f, width() / 2.0f - 1),
                           flags);
      }
      gfx::ScopedCanvas scoped(canvas);
      if (!on) {
        canvas->SaveLayerAlpha(GetState() == STATE_HOVERED ? 230 : 153);
      }
      if (!emoji_.empty()) {
        PaintEmoji(canvas, emoji_, gfx::FontList().DeriveWithSizeDelta(1),
                   center, /*grey=*/!on);
      } else {
        PaintIcon(canvas, *icon_,
                  gfx::RectF(center.x() - 7, center.y() - 7, 14, 14), accent_);
      }
      if (!on) {
        canvas->Restore();
      }
      return;
    }
    if (active_ || dragging_) {
      canvas->DrawCircle(center, kPillSize / 2.0f, flags);
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(1.5f);
      canvas->DrawCircle(center, kPillSize / 2.0f + 3, flags);
    } else {
      flags.setAlphaf(GetState() == STATE_HOVERED ? 0.9f : 0.6f);
      canvas->DrawCircle(center, kPillSize / 2.0f - 1, flags);
    }
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    press_x_ = event.x();
    dragging_ = false;
    return views::Button::OnMousePressed(event);
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    if (!dragging_ && std::abs(event.x() - press_x_) > 4) {
      dragging_ = true;
      SchedulePaint();
    }
    if (!dragging_) {
      return views::Button::OnMouseDragged(event);
    }
    gfx::Point point = event.location();
    views::View::ConvertPointToTarget(this, parent(), &point);
    drag_.move.Run(this, point.x());
    return true;
  }

  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (dragging_) {
      dragging_ = false;
      drag_.end.Run(this, /*commit=*/true);
      return;  // Not a click.
    }
    views::Button::OnMouseReleased(event);
  }

  void OnMouseCaptureLost() override {
    if (dragging_) {
      dragging_ = false;
      drag_.end.Run(this, /*commit=*/false);
    }
    views::Button::OnMouseCaptureLost();
  }

 private:
  const std::string space_id_;
  const SkColor accent_;
  const std::optional<Icon> icon_;
  const std::u16string emoji_;
  const bool active_;
  const bool audible_;
  const bool news_;
  bool drop_highlight_ = false;
  DragCallbacks drag_;
  base::RepeatingCallback<void(SpacePill*)> show_menu_;
  int press_x_ = 0;
  bool dragging_ = false;
};

BEGIN_METADATA(SpacePill)
END_METADATA

// "···": 22 px, tertiary, hover background (kept while its menu is open).
class MoreButton : public views::Button {
  METADATA_HEADER(MoreButton, views::Button)

 public:
  explicit MoreButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    motion::FadeHover(this);
    SetTooltipText(Tr(u"Options du Space"));
    GetViewAccessibility().SetName(Tr(u"Options du Space"));
  }
  void set_dark(bool dark) { dark_ = dark; }
  void set_open(bool open) {
    open_ = open;
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::RectF bounds(GetLocalBounds());
    if (const double lit = open_ || GetState() == STATE_PRESSED
                               ? 1
                               : hover_animation().GetCurrentValue();
        lit > 0) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(
          motion::Part(dark_ ? tokens::kHoverDark : tokens::kHoverLight, lit));
      canvas->DrawRoundRect(bounds, 6, flags);
    }
    const gfx::PointF c = bounds.CenterPoint();
    PaintIcon(canvas, Icon::kMore, gfx::RectF(c.x() - 7, c.y() - 7, 14, 14),
              dark_ ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight);
  }

 private:
  bool dark_ = false;
  bool open_ = false;
};

BEGIN_METADATA(MoreButton)
END_METADATA

// The open tabs filter, beside "···": an eye, crossed out on the Space's color
// while only the open tabs show.
class OpenTabsButton : public views::Button {
  METADATA_HEADER(OpenTabsButton, views::Button)

 public:
  explicit OpenTabsButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    motion::FadeHover(this);
    Set(/*open_only=*/false, /*dark=*/false, SK_ColorTRANSPARENT);
  }

  void Set(bool open_only, bool dark, SkColor accent) {
    open_only_ = open_only;
    dark_ = dark;
    accent_ = accent;
    const std::u16string name =
        open_only ? Tr(u"Afficher tous les onglets")
                  : Tr(u"Afficher seulement les onglets ouverts");
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::RectF bounds(GetLocalBounds());
    const double lit =
        GetState() == STATE_PRESSED ? 1 : hover_animation().GetCurrentValue();
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (open_only_) {
      flags.setColor(
          SkColorSetA(accent_, static_cast<U8CPU>(0x26 + lit * 0x1A)));
      canvas->DrawRoundRect(bounds, 6, flags);
    } else if (lit > 0) {
      flags.setColor(
          motion::Part(dark_ ? tokens::kHoverDark : tokens::kHoverLight, lit));
      canvas->DrawRoundRect(bounds, 6, flags);
    }
    const gfx::PointF c = bounds.CenterPoint();
    PaintIcon(canvas, open_only_ ? Icon::kEyeOff : Icon::kEye,
              gfx::RectF(c.x() - 7, c.y() - 7, 14, 14),
              open_only_ ? accent_
              : dark_    ? tokens::kTextTertiaryDark
                         : tokens::kTextTertiaryLight);
  }

 private:
  bool open_only_ = false;
  bool dark_ = false;
  SkColor accent_ = SK_ColorTRANSPARENT;
};

BEGIN_METADATA(OpenTabsButton)
END_METADATA

// The bottom bar's "+": a cross while its menu is open.
class AddButton : public views::Button {
  METADATA_HEADER(AddButton, views::Button)

 public:
  static constexpr int kSize = 28;

  explicit AddButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    motion::FadeHover(this);
    SetTooltipText(Tr(u"Créer ou ouvrir"));
    GetViewAccessibility().SetName(Tr(u"Créer ou ouvrir"));
    SetPreferredSize(gfx::Size(kSize, kSize));
  }

  bool open() const { return open_; }
  void SetOpen(bool open) {
    open_ = open;
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    const gfx::RectF bounds(GetLocalBounds());
    const double lit = open_ || GetState() == STATE_PRESSED
                           ? 1
                           : hover_animation().GetCurrentValue();
    if (lit > 0) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(
          motion::Part(dark ? tokens::kHoverDark : tokens::kHoverLight, lit));
      canvas->DrawRoundRect(bounds, 7, flags);
    }
    const gfx::PointF c = bounds.CenterPoint();
    PaintIcon(
        canvas, open_ ? Icon::kX : Icon::kPlus,
        gfx::RectF(c.x() - 7.5f, c.y() - 7.5f, 15, 15),
        color_utils::AlphaBlend(
            dark ? tokens::kTextDark : tokens::kTextLight,
            dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight,
            static_cast<float>(lit)));
  }

 private:
  bool open_ = false;
};

BEGIN_METADATA(AddButton)
END_METADATA

// "+ Ajouter des extensions": the empty extensions row, to the Chrome Web
// Store (a row's look: secondary text, the hover tint).
class AddExtensionsButton : public views::Button {
  METADATA_HEADER(AddExtensionsButton, views::Button)

 public:
  explicit AddExtensionsButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    GetViewAccessibility().SetName(Tr(u"Ajouter des extensions"));
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(dark ? tokens::kHoverDark : tokens::kHoverLight);
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), tokens::kRadiusRow,
                            flags);
    }
    const SkColor color =
        dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;
    PaintIcon(canvas, Icon::kPlus, gfx::RectF(8, height() / 2.0f - 7, 14, 14),
              color);
    canvas->DrawStringRectWithFlags(
        Tr(u"Ajouter des extensions"), gfx::FontList(), color,
        gfx::Rect(30, 0, std::max(0, width() - 34), height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }
};

BEGIN_METADATA(AddExtensionsButton)
END_METADATA

// The extensions row (the mockup's "Ligne"): a hairline across the sidebar,
// then Chromium's extensions, 30 px tiles 10 px in, 5 px under the line.
class ExtensionsRow : public views::View {
  METADATA_HEADER(ExtensionsRow, views::View)

 public:
  static constexpr int kHeight = 36;

  // `add`: "Ajouter des extensions", shown while there is none.
  explicit ExtensionsRow(views::Button::PressedCallback add) {
    host_ = AddChildView(std::make_unique<views::View>());
    host_->SetUseDefaultFillLayout(true);
    add_ = AddChildView(std::make_unique<AddExtensionsButton>(std::move(add)));
    add_->SetVisible(false);
  }

  views::View* host() { return host_; }

  void SetEmpty(bool empty) {
    if (add_->GetVisible() != empty) {
      add_->SetVisible(empty);
      host_->SetVisible(!empty);
      InvalidateLayout();
    }
  }

  void Layout(PassKey) override {
    // The whole width: Chromium's animated layout shows as many extensions
    // as the room it is given, not its preferred size.
    host_->SetBounds(10, 6, std::max(0, width() - 20), 30);
    add_->SetBounds(10, 6, std::max(0, width() - 20), 30);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    canvas->FillRect(gfx::Rect(0, 0, width(), 1),
                     IsDarkTheme(this) ? tokens::kHairDark
                                       : tokens::kHairLight);
  }

  void ChildPreferredSizeChanged(views::View* child) override {
    InvalidateLayout();
  }

 private:
  raw_ptr<views::View> host_ = nullptr;
  raw_ptr<views::View> add_ = nullptr;
};

BEGIN_METADATA(ExtensionsRow)
END_METADATA

// The bottom bar's grid button: shows or hides the extensions row; on a
// field tint while shown (the mockup's).
class ExtensionsToggle : public views::Button,
                         public views::ContextMenuController {
  METADATA_HEADER(ExtensionsToggle, views::Button)

 public:
  // `menu`: its right-click menu (the Chrome Web Store, the extensions'
  // management page).
  ExtensionsToggle(PressedCallback callback, BroMenu::PageFactory menu)
      : views::Button(std::move(callback)), menu_(std::move(menu)) {
    motion::FadeHover(this);
    SetPreferredSize(gfx::Size(28, 28));
    set_context_menu_controller(this);
  }

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override {
    BroMenu::ShowAt(this, point, menu_, accent_);
  }

  void set_accent(SkColor accent) { accent_ = accent; }

  void SetOn(bool on) {
    if (on_ == on && !GetTooltipText().empty()) {
      return;
    }
    on_ = on;
    const std::u16string text = on ? Tr(u"Masquer les extensions")
                                   : Tr(u"Afficher les extensions");
    SetTooltipText(text);
    GetViewAccessibility().SetName(text);
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    const gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (const double lit = GetState() == STATE_PRESSED
                               ? 1
                               : hover_animation().GetCurrentValue();
        lit > 0) {
      flags.setColor(
          motion::Part(dark ? tokens::kHoverDark : tokens::kHoverLight, lit));
      canvas->DrawRoundRect(bounds, 7, flags);
    } else if (on_) {
      flags.setColor(dark ? tokens::kFieldDark : tokens::kFieldLight);
      canvas->DrawRoundRect(bounds, 7, flags);
    }
    const gfx::PointF c = bounds.CenterPoint();
    PaintIcon(canvas, Icon::kExtensions,
              gfx::RectF(c.x() - 7.5f, c.y() - 7.5f, 15, 15),
              on_ ? (dark ? tokens::kTextDark : tokens::kTextLight)
                  : (dark ? tokens::kTextSecondaryDark
                          : tokens::kTextSecondaryLight));
  }

 private:
  BroMenu::PageFactory menu_;
  SkColor accent_ = SK_ColorTRANSPARENT;
  bool on_ = false;
};

BEGIN_METADATA(ExtensionsToggle)
END_METADATA

}  // namespace

// Puts every extension in the sidebar's row, as the mockup shows them all:
// those already installed once, new ones as they come. One taken out from
// the row's "···" menu stays out.
class ExtensionsPinner : public ToolbarActionsModel::Observer {
 public:
  // `changed`: an extension came or went (the row shows "Ajouter" when
  // there is none).
  ExtensionsPinner(Profile* profile, base::RepeatingClosure changed)
      : profile_(profile),
        model_(ToolbarActionsModel::Get(profile)),
        changed_(std::move(changed)) {
    if (!model_) {
      return;
    }
    model_->AddObserver(this);
    if (model_->actions_initialized()) {
      OnToolbarModelInitialized();
    }
  }

  // Pins outside the model's notifications (they may not nest).
  void PinSoon(std::optional<ToolbarActionsModel::ActionId> only) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ExtensionsPinner::Pin,
                                  weak_factory_.GetWeakPtr(), std::move(only)));
  }

  void Pin(std::optional<ToolbarActionsModel::ActionId> only) {
    if (!model_ || !model_->actions_initialized()) {
      return;
    }
    if (only) {
      if (model_->HasAction(*only) && !model_->IsActionPinned(*only)) {
        model_->SetActionVisibility(*only, true);
      }
      return;
    }
    PrefService* prefs = profile_->GetPrefs();
    if (prefs->GetBoolean(spaces::kExtensionsAllPinnedPref)) {
      return;
    }
    const std::vector<ToolbarActionsModel::ActionId> ids(
        model_->action_ids().begin(), model_->action_ids().end());
    for (const ToolbarActionsModel::ActionId& id : ids) {
      if (!model_->IsActionPinned(id)) {
        model_->SetActionVisibility(id, true);
      }
    }
    prefs->SetBoolean(spaces::kExtensionsAllPinnedPref, true);
  }
  ~ExtensionsPinner() override {
    if (model_) {
      model_->RemoveObserver(this);
    }
  }

  // ToolbarActionsModel::Observer:
  void OnToolbarActionAdded(const ToolbarActionsModel::ActionId& id) override {
    PinSoon(id);
    changed_.Run();
  }
  void OnToolbarActionRemoved(
      const ToolbarActionsModel::ActionId& id) override {
    changed_.Run();
  }
  void OnToolbarActionUpdated(
      const ToolbarActionsModel::ActionId& id) override {}
  void OnToolbarModelInitialized() override {
    PinSoon(std::nullopt);
    changed_.Run();
  }
  void OnToolbarPinnedActionsChanged() override {}
  void OnToolbarActionsModelShutdown() override {
    model_->RemoveObserver(this);
    model_ = nullptr;
  }

 private:
  const raw_ptr<Profile> profile_;
  raw_ptr<ToolbarActionsModel> model_;
  base::RepeatingClosure changed_;
  base::WeakPtrFactory<ExtensionsPinner> weak_factory_{this};
};

namespace {

// An open folder at the root of the pinned sites, with its rows (its sites,
// its folders): the first and last rows of each, in `list`'s children.
std::vector<std::pair<views::View*, views::View*>> FolderCards(
    views::View* list) {
  std::vector<std::pair<views::View*, views::View*>> cards;
  const auto& children = list->children();
  for (size_t i = 0; i < children.size(); ++i) {
    auto* folder = views::AsViewClass<FolderRow>(children[i]);
    if (!folder || folder->indent() != 0) {
      continue;
    }
    size_t last = i;
    while (last + 1 < children.size()) {
      views::View* next = children[last + 1];
      auto* row = views::AsViewClass<SidebarTabRow>(next);
      auto* inner = views::AsViewClass<FolderRow>(next);
      if (!(row && row->spec().indent > 0) && !(inner && inner->indent() > 0)) {
        break;
      }
      ++last;
    }
    // A card only open, with its rows: closed, a folder is a row as the
    // others.
    if (last != i) {
      cards.emplace_back(children[i], children[last]);
    }
    i = last;
  }
  return cards;
}

// How far `row` is from its place while it moves (RowsMotion).
float RowOffset(const views::View* row) {
  return row->layer() ? row->layer()->transform().To2dTranslation().y() : 0;
}

// A row's key without what may change while it stays the same one: its
// pinned site, else its tab; a folder open or closed.
std::string RowIdentity(const std::string& key) {
  const std::vector<std::string> parts =
      base::SplitString(key, ":", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL);
  if ((parts[0] == "r" || parts[0] == "s") && parts.size() > 2) {
    return parts[1].empty() ? "t:" + parts[2] : "e:" + parts[1];
  }
  if ((parts[0] == "f" || parts[0] == "g") && parts.size() > 1) {
    return parts[0] + ":" + parts[1];
  }
  return key;
}

// The pinned folders as cards (the design's): each folder and its open
// rows on a rounded, lighter background; 8 px between a card and what is
// around it.
class FolderCardsBackground : public views::Background {
 public:
  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(IsDarkTheme(view) ? SkColorSetA(SK_ColorWHITE, 0x10)
                                     : SkColorSetA(SK_ColorWHITE, 0x59));
    for (const auto& [first, last] : FolderCards(view)) {
      // As wide as the rows' backgrounds (and the tabs switch above), 4 px
      // above and below its rows; with them while they move.
      const float top = first->y() + RowOffset(first);
      const float bottom = last->bounds().bottom() + RowOffset(last);
      gfx::RectF card(first->x() + 6, top - 4, first->width() - 12,
                      std::max(0.0f, bottom - top) + 8);
      canvas->DrawRoundRect(card, 12, flags);
    }
  }
};

// The pinned sites' actions.
BroMenu::PageFactory PinnedMenu(base::WeakPtr<SpacesController> c) {
  return base::BindRepeating(
      [](base::WeakPtr<SpacesController> c) {
        BroMenu::Page page;
        if (!c) {
          return page;
        }
        page.items.push_back(
            {.text = Tr(u"Nouveau dossier"),
             .icon = Icon::kFolder,
             .run = base::BindRepeating(&SpacesController::NewFolder, c,
                                        std::string())});
        page.items.push_back(
            {.text = Tr(u"Épingler l'onglet actif"),
             .icon = Icon::kPin,
             .run = base::BindRepeating(&SpacesController::PinActiveTab, c)});
        return page;
      },
      std::move(c));
}

// The open tabs of device `device_id` in the shown Space (iCloud sync): a
// click opens one here.
BroMenu::PageFactory DeviceTabsMenu(base::WeakPtr<SpacesController> c,
                                    std::string device_id) {
  return base::BindRepeating(
      [](base::WeakPtr<SpacesController> c, const std::string& device_id) {
        BroMenu::Page page;
        sync::BroSyncService* sync =
            c ? sync::BroSyncService::ForProfile(c->profile()) : nullptr;
        if (!sync) {
          return page;
        }
        for (const sync::BroSyncService::RemoteDevice& device :
             sync->OtherDevices()) {
          if (device.id != device_id) {
            continue;
          }
          for (const sync::BroSyncService::RemoteTab& tab : device.tabs) {
            if (tab.space_id != c->active_space().id) {
              continue;
            }
            GURL url(tab.url);
            page.items.push_back(
                {.text = tab.title.empty() ? base::UTF8ToUTF16(url.host())
                                           : tab.title,
                 .icon = Icon::kGlobe,
                 .run = base::BindRepeating(&SpacesController::OpenInNewTab,
                                            c, url)});
          }
        }
        return page;
      },
      std::move(c), std::move(device_id));
}

// The divider's menu (right click): the pinned sites' actions, then
// today's (clean, the archive delay).
BroMenu::PageFactory SectionsMenu(base::WeakPtr<SpacesController> c) {
  return base::BindRepeating(
      [](base::WeakPtr<SpacesController> c) {
        BroMenu::Page page = PinnedMenu(c).Run();
        if (!c) {
          return page;
        }
        page.items.push_back(
            {.text = Tr(u"Nettoyer Aujourd'hui"),
             .icon = Icon::kClean,
             .trailing = shortcuts::ShortcutLabel(IDC_BRO_CLEAN_TODAY),
             .run = base::BindRepeating(&SpacesController::CleanToday, c),
             .separator_before = true});
        page.items.push_back(
            {.text = Tr(u"Archiver après $1",
                        {spaces::ArchiveAfterLabel(c->ArchiveAfterHours())}),
             .icon = Icon::kClock,
             .trailing = u"›",
             .page = base::BindRepeating(
                 [](base::WeakPtr<SpacesController> c) {
                   BroMenu::Page page{
                       .title = Tr(u"Archiver les onglets inactifs après")};
                   if (!c) {
                     return page;
                   }
                   for (int hours : spaces::kArchiveAfterChoices) {
                     std::u16string label = spaces::ArchiveAfterLabel(hours);
                     label[0] = base::ToUpperASCII(label[0]);
                     page.items.push_back(
                         {.text = label,
                          .trailing =
                              c->ArchiveAfterHours() == hours ? u"✓" : u"",
                          .run = base::BindRepeating(
                              &SpacesController::SetArchiveAfterHours, c,
                              hours)});
                   }
                   return page;
                 },
                 c)});
        return page;
      },
      std::move(c));
}

}  // namespace

// "● Perso (eye) ···": the active Space's icon (or pastille) and name, the open
// tabs filter, and its menu (icon, color, rename, delete). Double-click the
// name to rename it.
class SidebarView::SpaceTitle : public views::View {
  METADATA_HEADER(SpaceTitle, views::View)

 public:
  // The name's row, 4 px above the list.
  static constexpr int kRowHeight = 32;
  static constexpr int kHeight = kRowHeight + 4;

  // `toggle_filter`: the eye was clicked.
  SpaceTitle(SpacesController* controller, base::RepeatingClosure toggle_filter)
      : controller_(controller) {
    label_ = AddChildView(std::make_unique<views::Label>());
    label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    label_->SetAutoColorReadabilityEnabled(false);
    // Sits on translucent layers: no subpixel text.
    label_->SetSubpixelRenderingEnabled(false);
    label_->SetFontList(
        gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
    label_->SetTooltipText(Tr(u"Double-clic pour renommer"));
    more_ = AddChildView(std::make_unique<MoreButton>(base::BindRepeating(
        &SpaceTitle::ToggleMenu, base::Unretained(this))));
    filter_ = AddChildView(
        std::make_unique<OpenTabsButton>(std::move(toggle_filter)));
    // Both show under the pointer only (as Arc's "···"), while the menu is
    // open, and while some tabs are hidden.
    more_->SetVisible(false);
    filter_->SetVisible(false);
    SetNotifyEnterExitOnChild(true);
  }

  void OnMouseEntered(const ui::MouseEvent& event) override {
    hovered_ = true;
    UpdateButtons();
  }

  void OnMouseExited(const ui::MouseEvent& event) override {
    hovered_ = false;
    UpdateButtons();
  }

  void UpdateButtons() {
    const bool visible = menu_open_ || hovered_ || open_only_;
    if (more_->GetVisible() != visible) {
      more_->SetVisible(visible);
      filter_->SetVisible(visible);
      // The name has all the row without them.
      InvalidateLayout();
    }
  }

  void SetSpace(const spaces::Space& space, bool dark, bool open_only) {
    if (space.id != space_id_) {
      EndRename(std::nullopt);
    }
    space_id_ = space.id;
    accent_ = spaces::AccentColor(space.hue);
    icon_ = SpaceIconFromName(space.icon);
    emoji_ = SpaceEmoji(space.icon);
    label_->SetText(base::UTF8ToUTF16(space.name));
    label_->SetEnabledColor(dark ? tokens::kTextDark : tokens::kTextLight);
    more_->set_dark(dark);
    open_only_ = open_only;
    filter_->Set(open_only, dark, accent_);
    UpdateButtons();
    InvalidateLayout();
    SchedulePaint();
  }

  // The window drags from the title's empty space only.
  bool IsCaptionAt(const gfx::Point& point) const {
    gfx::Rect name = label_->bounds();
    name.set_width(std::min(name.width(), label_->GetPreferredSize().width()));
    return !name.Contains(point) && !more_->bounds().Contains(point) &&
           !filter_->bounds().Contains(point) &&
           !(field_ && field_->bounds().Contains(point));
  }

  void StartRename() {
    if (field_) {
      return;
    }
    field_ = AddChildView(std::make_unique<InlineRenameField>(
        std::u16string(label_->GetText()), Tr(u"Nom du Space"), accent_,
        /*semibold=*/true,
        base::BindOnce(&SpaceTitle::EndRename, weak_factory_.GetWeakPtr())));
    label_->SetVisible(false);
    InvalidateLayout();
    field_->Begin();
  }

  // "Choisir un emoji…": a field where the Mac's emoji panel types; the first
  // character picked becomes the Space's icon.
  void StartEmojiPick() {
    if (field_) {
      return;
    }
    field_ = AddChildView(std::make_unique<InlineRenameField>(
        std::u16string(), Tr(u"Emoji du Space"), accent_,
        /*semibold=*/true,
        base::BindOnce(&SpaceTitle::EndEmojiPick,
                       weak_factory_.GetWeakPtr())));
    field_->set_end_on_text(true);
    label_->SetVisible(false);
    InvalidateLayout();
    field_->Begin();
    ui::ShowEmojiPanel();
  }

  void ToggleMenu() {
    if (BroMenu::ClosedJustNow()) {
      return;  // This click closed it.
    }
    more_->set_open(true);
    menu_open_ = true;
    UpdateButtons();
    BroMenu::ShowBelow(
        more_, SpaceMenuPage(controller_->GetWeakPtr(), space_id_,
                             weak_factory_.GetWeakPtr()),
        accent_,
        base::BindOnce(
            [](base::WeakPtr<SpaceTitle> self) {
              if (self) {
                self->more_->set_open(false);
                self->menu_open_ = false;
                self->UpdateButtons();
              }
            },
            weak_factory_.GetWeakPtr()));
  }

  // The menu of the Space `space_id`, over `anchor` (its pastille).
  void ShowMenuAbove(const std::string& space_id, views::View* anchor) {
    const spaces::Space* space = FindSpace(*controller_, space_id);
    if (!space) {
      return;
    }
    BroMenu::ShowAbove(anchor,
                       SpaceMenuPage(controller_->GetWeakPtr(), space_id,
                                     weak_factory_.GetWeakPtr()),
                       spaces::AccentColor(space->hue));
  }

  base::WeakPtr<SpaceTitle> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  // Opens the menu on `page` ("", "icon", "color",
  // "favorites", "search", "delete").
  void ShowMenuAt(const std::string& page) {
    ToggleMenu();
    if (page.empty()) {
      return;
    }
    BroMenu::Page root = SpaceMenuPage(controller_->GetWeakPtr(), space_id_,
                                       weak_factory_.GetWeakPtr())
                             .Run();
    const size_t index = page == "icon"        ? 1
                         : page == "color"     ? 2
                         : page == "favorites" ? 4
                         : page == "profile" || page == "newprofile" ? 5
                         : page == "search"    ? 6
                                               : root.items.size() - 1;
    if (index < root.items.size() && root.items[index].page) {
      BroMenu::OpenPage(root.items[index].page);
      if (page == "newprofile") {
        BroMenu::OpenPage(root.items[index].page.Run().items.back().page);
      }
    }
  }

  void Layout(PassKey) override {
    // The mockup: the icon (14 px) 15 px in, the name at 34 px, "···"
    // (22 px) 16 px from the edge, the eye on its left.
    const int more_x = width() - 16 - 22;
    more_->SetBounds(more_x, (kRowHeight - 22) / 2, 22, 22);
    filter_->SetBounds(more_x - 2 - 22, (kRowHeight - 22) / 2, 22, 22);
    constexpr int kTextX = 34;
    const int right = more_->GetVisible() ? filter_->x() - 8 : width() - 16;
    const int text_width = std::max(0, right - kTextX);
    label_->SetBounds(kTextX, 0, text_width, kRowHeight);
    if (field_) {
      field_->SetBounds(kTextX - 6, (kRowHeight - 22) / 2, text_width + 6, 22);
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    // Centered on the name's capitals, not on the label's box (which holds
    // the descenders too, and put the pastille below the name).
    const gfx::FontList& font = label_->font_list();
    const float text_top =
        label_->y() + (label_->height() - font.GetHeight()) / 2.0f;
    const gfx::PointF center(
        22, text_top + font.GetBaseline() - font.GetCapHeight() / 2.0f);
    if (!emoji_.empty()) {
      PaintEmoji(canvas, emoji_, gfx::FontList().DeriveWithSizeDelta(1),
                 center);
      return;
    }
    if (icon_) {
      PaintIcon(canvas, *icon_,
                gfx::RectF(center.x() - 7, center.y() - 7, 14, 14), accent_);
      return;
    }
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(accent_);
    canvas->DrawCircle(center, 4, flags);
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (event.IsOnlyLeftMouseButton() && event.GetClickCount() == 2 &&
        !IsCaptionAt(event.location())) {
      StartRename();
      return true;
    }
    return false;
  }

 private:
  // Renaming and the emoji field happen here, on the active Space: a menu
  // opened from another Space's pastille switches to that Space first.
  static void InTitle(base::WeakPtr<SpacesController> c,
                      const std::string& id,
                      base::WeakPtr<SpaceTitle> title,
                      void (SpaceTitle::*start)()) {
    if (c) {
      c->ActivateSpace(id);
    }
    // After the menu rebuilds: closes it, then the field.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<SpaceTitle> title,
                          void (SpaceTitle::*start)()) {
                         BroMenu::Close();
                         if (title) {
                           (title.get()->*start)();
                         }
                       },
                       title, start));
  }

  static BroMenu::PageFactory SpaceMenuPage(
      base::WeakPtr<SpacesController> controller,
      std::string space_id,
      base::WeakPtr<SpaceTitle> title) {
    return base::BindRepeating(
        [](base::WeakPtr<SpacesController> c, std::string id,
           base::WeakPtr<SpaceTitle> title) {
          BroMenu::Page page;
          const spaces::Space* space = c ? FindSpace(*c, id) : nullptr;
          if (!space) {
            return page;
          }
          const SkColor accent = spaces::AccentColor(space->hue);
          // A folder in this Space's pinned sites (shown first if it is
          // another Space).
          page.items.push_back(
              {.text = Tr(u"Nouveau dossier"),
               .icon = Icon::kFolder,
               .run = base::BindRepeating(
                   [](base::WeakPtr<SpacesController> c, std::string id) {
                     if (!c) {
                       return;
                     }
                     if (c->active_space().id != id) {
                       c->ActivateSpace(id);
                     }
                     c->NewFolder();
                   },
                   c, id)});
          BroMenu::Item icon{.text = Tr(u"Définir l’icône…"),
                             .trailing = u"›",
                             .separator_before = true};
          if (std::optional<Icon> current = SpaceIconFromName(space->icon)) {
            icon.icon = current;
            icon.icon_color = accent;
          } else if (std::u16string emoji = SpaceEmoji(space->icon);
                     !emoji.empty()) {
            icon.emoji = std::move(emoji);
          } else {
            icon.dot = accent;
            icon.dot_size = 8;
          }
          icon.page = IconPage(c, id, title);
          page.items.push_back(std::move(icon));
          page.items.push_back({.text = Tr(u"Couleur et ambiance…"),
                                .dot = accent,
                                .trailing = u"›",
                                .page = ColorPage(c, id, title)});
          page.items.push_back(
              {.text = Tr(u"Renommer…"),
               .icon = Icon::kPencil,
               .run = base::BindRepeating(&SpaceTitle::InTitle, c, id, title,
                                          &SpaceTitle::StartRename)});
          page.items.push_back({.text = space->own_favorites
                                            ? Tr(u"Favoris propres à ce Space")
                                            : Tr(u"Favoris partagés"),
                                .icon = Icon::kStar,
                                .trailing = u"›",
                                .page = FavoritesPage(c, id)});
          page.items.push_back(
              {.text = Tr(u"Profil : $1", {ProfileName(*c, space->profile)}),
               .icon = Icon::kPerson,
               .trailing = u"›",
               .page = ProfilePage(c, id)});
          if (c->SearchEngines().size() > 1) {
            page.items.push_back({.text = SearchLabel(*c, *space),
                                  .icon = Icon::kSearch,
                                  .trailing = u"›",
                                  .page = SearchPage(c, id)});
          }
          page.items.push_back({.text = Tr(u"Supprimer le Space"),
                                .icon = Icon::kX,
                                .page = DeletePage(c, id),
                                .enabled = c->spaces().size() > 1,
                                .separator_before = true});
          return page;
        },
        controller, std::move(space_id), title);
  }

  static std::u16string ProfileName(const SpacesController& c,
                                    const std::string& profile) {
    for (const spaces::SpaceProfile& each : c.SpaceProfiles()) {
      if (each.id == profile) {
        return base::UTF8ToUTF16(each.name);
      }
    }
    return Tr(u"Commun");
  }

  // The profile of the Space: the common one, or one with its own sign-ins
  // (space_profiles.h).
  static BroMenu::PageFactory ProfilePage(base::WeakPtr<SpacesController> c,
                                          std::string id) {
    return base::BindRepeating(
        [](base::WeakPtr<SpacesController> c, std::string id) {
          BroMenu::Page page{.title = Tr(u"Profil")};
          const spaces::Space* space = c ? FindSpace(*c, id) : nullptr;
          if (!space) {
            return page;
          }
          page.text = Tr(u"Chaque profil a ses connexions, son historique, "
                         u"ses mots de passe et ses extensions.");
          std::vector<spaces::SpaceProfile> all = c->SpaceProfiles();
          all.insert(all.begin(), {std::string(), base::UTF16ToUTF8(
                                                      Tr(u"Commun"))});
          for (const spaces::SpaceProfile& each : all) {
            const bool current = each.id == space->profile;
            BroMenu::Item item{.text = base::UTF8ToUTF16(each.name),
                               .trailing = current ? u"✓" : u""};
            if (current) {
              item.run = base::DoNothing();  // Already.
            } else {
              item.page = ChangeProfilePage(c, id, each);
            }
            page.items.push_back(std::move(item));
          }
          // Named after the Space; Réglages renames it.
          page.items.push_back(
              {.text = Tr(u"Nouveau profil…"),
               .icon = Icon::kPlus,
               .page = ChangeProfilePage(
                   c, id,
                   {std::string(), c->FreeProfileName(space->name)},
                   /*create=*/true),
               .separator_before = true});
          return page;
        },
        std::move(c), std::move(id));
  }

  // Asked first: the Space's pages open again, signed out.
  static BroMenu::PageFactory ChangeProfilePage(
      base::WeakPtr<SpacesController> c,
      std::string id,
      spaces::SpaceProfile profile,
      bool create = false) {
    return base::BindRepeating(
        [](base::WeakPtr<SpacesController> c, std::string id,
           spaces::SpaceProfile profile, bool create) {
          BroMenu::Page page{
              .title = create ? Tr(u"Nouveau profil") : Tr(u"Changer de profil")};
          const spaces::Space* space = c ? FindSpace(*c, id) : nullptr;
          if (!space) {
            return page;
          }
          const std::u16string name = base::UTF8ToUTF16(profile.name);
          page.text =
              create
                  ? Tr(u"« $1 » aura ses propres connexions. Ses onglets se "
                       u"rouvrent : il faudra vous y reconnecter.",
                       {base::UTF8ToUTF16(space->name)})
                  : Tr(u"Les onglets de « $1 » se rouvrent avec les "
                       u"connexions du profil « $2 ».",
                       {base::UTF8ToUTF16(space->name), name});
          page.items.push_back(
              {.text = create ? Tr(u"Créer le profil « $1 »", {name})
                              : Tr(u"Passer au profil « $1 »", {name}),
               .icon = Icon::kPerson,
               .run = base::BindRepeating(
                   [](base::WeakPtr<SpacesController> c, std::string id,
                      spaces::SpaceProfile profile, bool create) {
                     if (c) {
                       c->SetSpaceProfile(
                           id, create ? c->AddSpaceProfile(profile.name)
                                      : profile.id);
                     }
                   },
                   c, id, profile, create)});
          return page;
        },
        std::move(c), std::move(id), std::move(profile), create);
  }

  // "Recherche : Google": Bro's engine, the same in every Space.
  static std::u16string SearchLabel(const SpacesController& c,
                                    const spaces::Space& space) {
    const std::vector<const TemplateURL*> engines = c.SearchEngines();
    return engines.empty()
               ? Tr(u"Moteur de recherche")
               : Tr(u"Recherche : $1", {engines.front()->short_name()});
  }

  // Bro's engine, for every Space (the browser's default search engine:
  // address field, command bar, new tab page).
  static BroMenu::PageFactory SearchPage(base::WeakPtr<SpacesController> c,
                                         std::string id) {
    return base::BindRepeating(
        [](base::WeakPtr<SpacesController> c, std::string id) {
          BroMenu::Page page{.title = Tr(u"Moteur de recherche")};
          if (!c) {
            return page;
          }
          page.text = Tr(
              u"Pour toutes les recherches, dans tous les Spaces : barre de "
              u"recherche, champ d’adresse, page d’un nouvel onglet.");
          const std::vector<const TemplateURL*> engines = c->SearchEngines();
          for (size_t i = 0; i < engines.size(); ++i) {
            page.items.push_back(
                {.text = engines[i]->short_name(),
                 .trailing = i == 0 ? u"✓" : u"",
                 .run = base::BindRepeating(
                     [](base::WeakPtr<SpacesController> c,
                        std::string keyword) {
                       if (c) {
                         c->SetSearchEngine(keyword);
                       }
                     },
                     c, base::UTF16ToUTF8(engines[i]->keyword()))});
          }
          return page;
        },
        std::move(c), std::move(id));
  }

  // The buttons at the top of the sidebar: the same in every Space, or its
  // own. "Les mêmes dans tous les Spaces" from a Space with its own puts
  // its own everywhere (asked first when that replaces other Spaces').
  static BroMenu::PageFactory FavoritesPage(base::WeakPtr<SpacesController> c,
                                            std::string id) {
    return base::BindRepeating(
        [](base::WeakPtr<SpacesController> c, std::string id) {
          BroMenu::Page page{.title = Tr(u"Favoris")};
          const spaces::Space* space = c ? FindSpace(*c, id) : nullptr;
          if (!space) {
            return page;
          }
          page.text = Tr(u"Les boutons en haut de la barre latérale.");
          auto everywhere = base::BindRepeating(
              [](base::WeakPtr<SpacesController> c, std::string id) {
                if (c) {
                  c->UseFavoritesEverywhere(id);
                }
              },
              c, id);
          const std::vector<std::string> replaced =
              c->SpacesWithOtherFavorites(id);
          // Shared by the Spaces of a profile.
          const bool profiles = !c->SpaceProfiles().empty();
          BroMenu::Item all{.text =
                                profiles
                                    ? Tr(u"Les mêmes dans tout le profil")
                                    : Tr(u"Les mêmes dans tous les Spaces"),
                            .trailing = space->own_favorites ? u"" : u"✓"};
          if (!space->own_favorites) {
            all.run = base::DoNothing();  // Already.
          } else if (replaced.empty()) {
            all.run = everywhere;
          } else {
            all.trailing = u"›";
            all.page = ReplaceFavoritesPage(c, id, everywhere);
          }
          page.items.push_back(std::move(all));
          page.items.push_back(
              {.text = Tr(u"Propres à ce Space"),
               .trailing = space->own_favorites ? u"✓" : u"",
               .run = base::BindRepeating(
                   [](base::WeakPtr<SpacesController> c, std::string id) {
                     if (c) {
                       c->SetOwnFavorites(id, true);
                     }
                   },
                   c, id)});
          // Shared here, but some Spaces keep their own: give them these.
          if (!space->own_favorites && !replaced.empty()) {
            page.items.push_back(
                {.text = profiles
                             ? Tr(u"Mettre ces favoris dans tout le profil")
                             : Tr(u"Mettre ces favoris dans tous les Spaces"),
                 .icon = Icon::kStar,
                 .trailing = u"›",
                 .page = ReplaceFavoritesPage(c, id, everywhere),
                 .separator_before = true});
          }
          return page;
        },
        std::move(c), std::move(id));
  }

  // "Remplacer les favoris ?": which Spaces lose theirs, then do it.
  static BroMenu::PageFactory ReplaceFavoritesPage(
      base::WeakPtr<SpacesController> c,
      std::string id,
      base::RepeatingClosure replace) {
    return base::BindRepeating(
        [](base::WeakPtr<SpacesController> c, std::string id,
           base::RepeatingClosure replace) {
          BroMenu::Page page{.title = Tr(u"Remplacer les favoris ?")};
          if (!c) {
            return page;
          }
          std::u16string names;
          for (const std::string& name : c->SpacesWithOtherFavorites(id)) {
            names += (names.empty() ? u"" : u", ") + base::UTF8ToUTF16(name);
          }
          page.text =
              c->SpaceProfiles().empty()
                  ? Tr(u"Les favoris de $1 seront remplacés par ceux de ce "
                       u"Space. Tous les Spaces auront ensuite les mêmes.",
                       {names})
                  : Tr(u"Les favoris de $1 seront remplacés par ceux de ce "
                       u"Space.",
                       {names});
          page.items.push_back({.text = Tr(u"Remplacer"),
                                .icon = Icon::kStar,
                                .run = replace});
          return page;
        },
        std::move(c), std::move(id), std::move(replace));
  }

  // A few ready-made ambiances, then one disc that sets everything: the
  // window follows the pointer, and keeps it when it is released.
  static BroMenu::PageFactory ColorPage(base::WeakPtr<SpacesController> c,
                                        std::string id,
                                        base::WeakPtr<SpaceTitle> title) {
    return base::BindRepeating(
        [](base::WeakPtr<SpacesController> c, std::string id,
           base::WeakPtr<SpaceTitle> title) {
          BroMenu::Page page{.title = Tr(u"Couleur et ambiance")};
          const spaces::Space* space = c ? FindSpace(*c, id) : nullptr;
          if (!space) {
            return page;
          }
          const spaces::SpaceTint tint = spaces::SpaceTint::For(
              space->hue, space->intensity, space->theme);
          using Apply =
              base::RepeatingCallback<void(const spaces::SpaceTint& tint)>;
          const Apply keep = base::BindRepeating(
              [](base::WeakPtr<SpacesController> c, std::string id,
                 const spaces::SpaceTint& tint) {
                if (c) {
                  c->PreviewTint(std::nullopt);
                  c->SetSpaceTint(id, tint);
                }
              },
              c, id);
          Apply preview = base::DoNothing();
          const bool shown = c->active_space().id == id;
          if (shown) {
            preview = base::BindRepeating(
                [](base::WeakPtr<SpacesController> c,
                   const spaces::SpaceTint& tint) {
                  if (c) {
                    c->PreviewTint(tint);
                  }
                },
                c);
          }

          for (const spaces::TintPreset& preset : spaces::TintPresets()) {
            BroMenu::Cell cell{
                .tooltip = Tr(preset.name),
                .dot = spaces::AccentColor(preset.tint.hue),
                .dot_end = spaces::AccentColor(preset.tint.end_hue),
                .selected = tint == preset.tint,
                .pick = base::BindRepeating(keep, preset.tint)};
            if (shown) {
              cell.hover = base::BindRepeating(
                  [](base::WeakPtr<SpacesController> c, spaces::SpaceTint tint,
                     bool hovered) {
                    if (c) {
                      c->PreviewTint(hovered ? std::optional(tint)
                                             : std::nullopt);
                    }
                  },
                  c, preset.tint);
            }
            page.cells.push_back(std::move(cell));
          }

          // The disc's middle is what the colors tint: the window's material
          // (the mockup's oklch(0.955 0.004 260); dark, the sidebar's glass).
          const bool dark =
              title && title->GetColorProvider() &&
              color_utils::IsDark(title->GetColorProvider()->GetColor(
                  ui::kColorWindowBackground));
          page.tint = BroMenu::TintPad{
              .tint = tint,
              .middle = dark ? SkColorSetRGB(0x24, 0x25, 0x28)
                             : SkColorSetRGB(0xEE, 0xF0, 0xF3),
              .preview = preview,
              .pick = keep};
          return page;
        },
        std::move(c), std::move(id), std::move(title));
  }

  static BroMenu::PageFactory IconPage(base::WeakPtr<SpacesController> c,
                                       std::string id,
                                       base::WeakPtr<SpaceTitle> title) {
    return base::BindRepeating(
        [](base::WeakPtr<SpacesController> c, std::string id,
           base::WeakPtr<SpaceTitle> title) {
          BroMenu::Page page{.title = Tr(u"Icône")};
          const spaces::Space* space = c ? FindSpace(*c, id) : nullptr;
          if (!space) {
            return page;
          }
          const std::optional<Icon> current = SpaceIconFromName(space->icon);
          const bool has_emoji = !SpaceEmoji(space->icon).empty();
          for (const auto& [name, label] : SpaceIconNames()) {
            const std::optional<Icon> icon = SpaceIconFromName(name);
            page.cells.push_back(
                {.tooltip = label,
                 .icon = icon,
                 .icon_color = spaces::AccentColor(space->hue),
                 .selected = !has_emoji && icon == current,
                 .pick = base::BindRepeating(
                     [](base::WeakPtr<SpacesController> c, std::string id,
                        std::string name) {
                       if (c) {
                         c->SetSpaceIcon(id, name);
                       }
                     },
                     c, id, name)});
          }
          // The "Pastille" cell is drawn as a dot, and tinted when chosen.
          // Or an emoji, from the Mac's panel.
          const std::u16string current_emoji = SpaceEmoji(space->icon);
          page.footer.push_back(
              {.text = Tr(u"Choisir un emoji…"),
               .icon = current_emoji.empty() ? std::optional(Icon::kPlus)
                                             : std::nullopt,
               .emoji = current_emoji,
               .run = base::BindRepeating(&SpaceTitle::InTitle, c, id, title,
                                          &SpaceTitle::StartEmojiPick)});
          return page;
        },
        std::move(c), std::move(id), std::move(title));
  }

  static BroMenu::PageFactory DeletePage(base::WeakPtr<SpacesController> c,
                                         std::string id) {
    return base::BindRepeating(
        [](base::WeakPtr<SpacesController> c, std::string id) {
          BroMenu::Page page{.title = Tr(u"Supprimer le Space")};
          const spaces::Space* space = c ? FindSpace(*c, id) : nullptr;
          const spaces::Space* neighbor = c ? c->NeighborOf(id) : nullptr;
          if (!space || !neighbor) {
            return page;
          }
          page.text = Tr(u"Ses onglets ouverts passent dans « $1 ». Ses "
                         u"sites épinglés sont supprimés.",
                         {base::UTF8ToUTF16(neighbor->name)});
          page.items.push_back(
              {.text = Tr(u"Supprimer « $1 »",
                          {base::UTF8ToUTF16(space->name)}),
               .icon = Icon::kX,
               .run = base::BindRepeating(
                   [](base::WeakPtr<SpacesController> c, std::string id) {
                     if (c) {
                       c->DeleteSpace(id);
                     }
                   },
                   c, id)});
          return page;
        },
        std::move(c), std::move(id));
  }

  static const spaces::Space* FindSpace(const SpacesController& c,
                                        const std::string& id) {
    auto it = std::ranges::find(c.spaces(), id, &spaces::Space::id);
    return it == c.spaces().end() ? nullptr : &*it;
  }

  void EndRename(std::optional<std::u16string> text) {
    if (!field_) {
      return;
    }
    RemoveChildViewT(field_.ExtractAsDangling());
    label_->SetVisible(true);
    InvalidateLayout();
    if (text) {
      // May refresh the sidebar: last thing done here.
      controller_->RenameSpace(space_id_, base::UTF16ToUTF8(*text));
    }
  }

  void EndEmojiPick(std::optional<std::u16string> text) {
    if (!field_) {
      return;
    }
    RemoveChildViewT(field_.ExtractAsDangling());
    label_->SetVisible(true);
    InvalidateLayout();
    if (!text) {
      return;
    }
    // Its first character (an emoji can be several code points).
    base::i18n::BreakIterator characters(
        *text, base::i18n::BreakIterator::BREAK_CHARACTER);
    if (characters.Init() && characters.Advance()) {
      // May refresh the sidebar: last thing done here.
      controller_->SetSpaceIcon(
          space_id_, SpaceEmojiName(characters.GetString()));
    }
  }

  const raw_ptr<SpacesController> controller_;
  std::string space_id_;
  SkColor accent_ = SK_ColorTRANSPARENT;
  std::optional<Icon> icon_;
  std::u16string emoji_;
  raw_ptr<views::Label> label_ = nullptr;
  raw_ptr<OpenTabsButton> filter_ = nullptr;
  raw_ptr<MoreButton> more_ = nullptr;
  bool open_only_ = false;
  bool menu_open_ = false;
  bool hovered_ = false;
  raw_ptr<InlineRenameField> field_ = nullptr;
  base::WeakPtrFactory<SpaceTitle> weak_factory_{this};
};

BEGIN_METADATA(SidebarView, SpaceTitle)
END_METADATA

// "+"'s menu: what Bro can make or open.
BroMenu::Page AddMenuPage(base::WeakPtr<BrowserWindowInterface> window,
                          base::WeakPtr<SpacesController> controller) {
  BroMenu::Page page;
  if (!window || !controller) {
    return page;
  }
  auto add = [&](std::u16string_view text, Icon icon, int command,
                 bool separator_before = false) -> BroMenu::Item& {
    page.items.push_back(
        {.text = Tr(text),
         .icon = icon,
         .trailing = shortcuts::ShortcutLabel(command),
         .run = base::BindRepeating(
             [](base::WeakPtr<BrowserWindowInterface> window, int command) {
               if (!window) {
                 return;
               }
               SidebarView* sidebar = SidebarView::ForWindow(window.get());
               if (!sidebar || !sidebar->RunCommand(command)) {
                 chrome::ExecuteCommand(window.get(), command);
               }
             },
             window, command),
         .separator_before = separator_before});
    return page.items.back();
  };
  add(u"Nouveau Space", Icon::kTarget, IDC_BRO_NEW_SPACE);
  page.items.push_back({.text = Tr(u"Nouveau dossier"),
                        .icon = Icon::kFolder,
                        .run = base::BindRepeating(&SpacesController::NewFolder,
                                                   controller, std::string())});
  add(u"Nouveau Little Bro", Icon::kLittleWindow, IDC_BRO_LITTLE_BRO,
      /*separator_before=*/true);
  add(u"Nouvelle fenêtre privée", Icon::kEye, IDC_NEW_INCOGNITO_WINDOW);
  tabs::TabInterface* active = controller->ActiveTab();
  add(u"Capturer la page", Icon::kCapture, IDC_BRO_CAPTURE).enabled = active;
  const bool split = active && active->IsSplit();
  add(split ? std::u16string_view(u"Séparer le split") : u"Ouvrir en split",
      split ? Icon::kUnsplit : Icon::kSplit, IDC_BRO_TOGGLE_SPLIT,
      /*separator_before=*/true)
      .enabled = active;
  add(u"Nouvel onglet", Icon::kPlus, IDC_NEW_TAB);
  return page;
}

// One pastille per Space; "+"'s menu.
class SidebarView::SpaceBar : public views::View {
  METADATA_HEADER(SpaceBar, views::View)

 public:
  // `show_menu`: a Space's menu over its pastille; `add_menu`: "+"'s.
  SpaceBar(
      SpacesController* controller,
      base::RepeatingCallback<void(const std::string&, views::View*)> show_menu,
      BroMenu::PageFactory add_menu)
      : controller_(controller),
        show_menu_(std::move(show_menu)),
        add_menu_(std::move(add_menu)) {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 2));
    layout->set_main_axis_alignment(
        views::BoxLayout::MainAxisAlignment::kCenter);
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
  }

  void Rebuild(bool compact) {
    compact_ = compact;
    if (dragging_) {
      return;  // The dragged pastille must stay; rebuilt when it lands.
    }
    RemoveAllChildViews();
    const SpacePill::DragCallbacks drag{
        base::BindRepeating(&SpaceBar::DragPill, base::Unretained(this)),
        base::BindRepeating(&SpaceBar::EndDrag, base::Unretained(this))};
    // The Spaces playing sound, and those with news.
    std::set<std::string> audible;
    std::set<std::string> news;
    for (const auto& [tab, space] : controller_->AllTabs()) {
      if (!space) {
        continue;
      }
      const SpacesController::TabState state = controller_->StateOf(tab);
      if (state.audible) {
        audible.insert(space->id);
      }
      if (state.news) {
        news.insert(space->id);
      }
    }
    for (const spaces::Space& space : controller_->spaces()) {
      const bool active = space.id == controller_->active_space().id;
      if (compact && !active) {
        continue;  // Collapsed sidebar: only the active Space's pastille.
      }
      AddChildView(std::make_unique<SpacePill>(
          base::BindRepeating(&SpacesController::ActivateSpace,
                              base::Unretained(controller_.get()), space.id),
          space, active, audible.contains(space.id), news.contains(space.id),
          drag,
          base::BindRepeating(
              [](base::RepeatingCallback<void(const std::string&,
                                              views::View*)> show_menu,
                 SpacePill* pill) { show_menu.Run(pill->space_id(), pill); },
              show_menu_)));
    }
    FitPills();
    InvalidateLayout();
  }

  void OnBoundsChanged(const gfx::Rect& previous_bounds) override {
    FitPills();
  }

  // "+": the sidebar's, at the bar's right end (see SidebarView::Layout).
  void SetAddButton(AddButton* add) { add_ = add; }
  AddButton* add_button() const { return add_; }

  void ShowAddMenu() {
    if (!add_ || BroMenu::ClosedJustNow()) {
      return;  // This click closed it.
    }
    if (add_->open()) {
      BroMenu::Close();
      return;
    }
    BroMenu::ShowAbove(add_, add_menu_,
                       spaces::AccentColor(controller_->active_space().hue),
                       base::BindOnce(
                           [](base::WeakPtr<SpaceBar> self) {
                             if (self && self->add_) {
                               self->add_->SetOpen(false);
                             }
                           },
                           weak_factory_.GetWeakPtr()));
    // After the last menu's closing, which may be this one's.
    add_->SetOpen(BroMenu::IsShowing());
  }

  // The Space whose pastille is under `screen_point`, if any.
  std::string SpaceAt(const gfx::Point& screen_point) {
    for (views::View* child : children()) {
      auto* pill = views::AsViewClass<SpacePill>(child);
      if (pill && pill->GetBoundsInScreen().Contains(screen_point)) {
        return pill->space_id();
      }
    }
    return std::string();
  }

  void SetDropSpace(const std::string& space_id) {
    for (views::View* child : children()) {
      if (auto* pill = views::AsViewClass<SpacePill>(child)) {
        pill->SetDropHighlight(!space_id.empty() &&
                               pill->space_id() == space_id);
      }
    }
  }

  // Many Spaces: the pastilles narrow (down to 16 px) rather than overflow
  // onto the bar's buttons.
  void FitPills() {
    const int count = static_cast<int>(children().size());
    if (count == 0 || width() == 0) {
      return;
    }
    const int size = std::clamp((width() - 2 * (count - 1)) / count, 16,
                                kPillHitSize);
    for (views::View* child : children()) {
      if (child->GetPreferredSize().width() != size) {
        child->SetPreferredSize(gfx::Size(size, kPillHitSize));
      }
    }
  }

  // The dragged pastille takes the place under the pointer (`x`, in the bar);
  // the others make room.
  void DragPill(SpacePill* pill, int x) {
    if (compact_) {
      return;
    }
    dragging_ = true;
    size_t target = 0;
    for (views::View* child : children()) {
      if (child != pill && views::IsViewClass<SpacePill>(child) &&
          child->bounds().CenterPoint().x() < x) {
        ++target;
      }
    }
    if (GetIndexOf(pill) != target) {
      ReorderChildView(pill, target);
      InvalidateLayout();
    }
  }

  void EndDrag(SpacePill* pill, bool commit) {
    dragging_ = false;
    std::optional<size_t> index = GetIndexOf(pill);
    // Posted: the pastille is still handling the mouse, and saving rebuilds
    // the bar.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpaceBar> bar, std::string id,
               std::optional<size_t> index, bool commit) {
              if (!bar) {
                return;
              }
              if (commit && index) {
                bar->controller_->MoveSpace(id, *index);
              }
              bar->Rebuild(bar->compact_);
            },
            weak_factory_.GetWeakPtr(), pill->space_id(), index, commit));
  }

  // Development aid: drags pastille `from` over pastille `to`, as the mouse
  // would.
  void DragForTest(size_t from, size_t to) {
    if (from >= children().size() || to >= children().size()) {
      return;
    }
    auto* pill = views::AsViewClass<SpacePill>(children()[from]);
    if (!pill) {
      return;
    }
    const views::View* over = children()[to];
    DragPill(pill, over->bounds().CenterPoint().x() + (to > from ? 2 : -2));
    EndDrag(pill, /*commit=*/true);
  }

 private:
  const raw_ptr<SpacesController> controller_;
  const base::RepeatingCallback<void(const std::string&, views::View*)>
      show_menu_;
  const BroMenu::PageFactory add_menu_;
  bool compact_ = false;
  bool dragging_ = false;
  raw_ptr<AddButton> add_ = nullptr;
  base::WeakPtrFactory<SpaceBar> weak_factory_{this};
};

BEGIN_METADATA(SidebarView, SpaceBar)
END_METADATA

namespace {

// Each window's sidebar (SidebarView::ForWindow).
std::vector<SidebarView*>& Sidebars() {
  static base::NoDestructor<std::vector<SidebarView*>> sidebars;
  return *sidebars;
}

// Development aid (--bro-other-window-test): each window's tabs, the
// active one in brackets.
void LogWindowsForTest(base::WeakPtr<BrowserWindowInterface> first,
                       base::WeakPtr<BrowserWindowInterface> second) {
  for (BrowserWindowInterface* window : {first.get(), second.get()}) {
    if (!window) {
      continue;
    }
    std::string hosts;
    TabStripModel* model = window->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      const std::string host(
          model->GetWebContentsAt(i)->GetVisibleURL().host());
      hosts += i == model->active_index() ? " [" + host + "]" : " " + host;
    }
    LOG(WARNING) << "Bro other-window-test: " << model->count()
                 << " onglet(s) :" << hosts;
  }
}

}  // namespace

// Two fingers swiped sideways on a trackpad, anywhere on the sidebar (like
// Arc): the list follows them, and past a quarter of the width the next
// Space (fingers to the left) or the previous one comes in; else it goes
// back. Vertical scrolls are left to the list. macOS sends the swipe as
// scroll events: MAY_BEGIN when the fingers land, NONE while they move,
// END when they lift, then the momentum's (INERTIAL_UPDATE, END), which the
// swipe keeps for itself.
class SidebarView::SpaceSwipe : public ui::EventHandler {
 public:
  explicit SpaceSwipe(SidebarView* sidebar) : sidebar_(sidebar) {}

  void OnScrollEvent(ui::ScrollEvent* event) override {
    switch (event->momentum_phase()) {
      case ui::EventMomentumPhase::MAY_BEGIN:
        state_ = State::kUndecided;
        dx_ = dy_ = 0;
        return;
      case ui::EventMomentumPhase::NONE:
        break;
      case ui::EventMomentumPhase::END:
        if (state_ == State::kSwiping) {
          sidebar_->EndSwipe(dx_);
          state_ = State::kDone;
          event->SetHandled();
        } else if (state_ == State::kDone) {
          event->SetHandled();
          state_ = State::kIdle;
        } else if (state_ == State::kIdle) {
          Wheel(event);
        } else {
          state_ = State::kIdle;
        }
        return;
      default:
        // The momentum after a swipe.
        if (state_ == State::kDone) {
          event->SetHandled();
        }
        return;
    }
    if (state_ == State::kIdle || state_ == State::kDone) {
      state_ = State::kUndecided;
      dx_ = dy_ = 0;
    }
    dx_ += event->x_offset();
    dy_ += event->y_offset();
    if (state_ == State::kUndecided) {
      if (std::abs(dx_) < 8 && std::abs(dy_) < 8) {
        return;
      }
      state_ = std::abs(dx_) > 1.4f * std::abs(dy_) ? State::kSwiping
                                                    : State::kScrolling;
    }
    if (state_ == State::kSwiping) {
      sidebar_->FollowSwipe(dx_);
      event->SetHandled();
    }
  }

 private:
  enum class State { kIdle, kUndecided, kSwiping, kScrolling, kDone };

  // A mouse's sideways wheel (its notches come without phases, each as an
  // END with its offsets; ⇧ with the vertical one too, macOS turns it
  // sideways): a notch shows the neighbor Space, one per kWheelPause however
  // fast the wheel spins.
  void Wheel(ui::ScrollEvent* event) {
    const float dx = event->x_offset();
    if (dx == 0 || std::abs(dx) <= std::abs(event->y_offset())) {
      return;
    }
    event->SetHandled();
    const base::TimeTicks now = base::TimeTicks::Now();
    if (now - last_wheel_ < kWheelPause) {
      return;
    }
    last_wheel_ = now;
    sidebar_->WheelSpace(dx);
  }

  static constexpr base::TimeDelta kWheelPause = base::Milliseconds(300);

  const raw_ptr<SidebarView> sidebar_;
  State state_ = State::kIdle;
  float dx_ = 0;
  float dy_ = 0;
  base::TimeTicks last_wheel_;
};

// The list's rows going to their new places: one opened comes out of the row
// above it, those below make room; a folder unfolds, its card with it. Their
// layers last as long as the movement.
class SidebarView::RowsMotion : public views::AnimationDelegateViews {
 public:
  struct Row {
    raw_ptr<views::View> view;
    // From where, and whether it fades in.
    int offset = 0;
    bool fresh = false;
  };

  RowsMotion(views::View* list, const std::vector<Row>& rows)
      : views::AnimationDelegateViews(list), list_(list) {
    for (const Row& row : rows) {
      if (row.view->layer()) {
        continue;
      }
      row.view->SetPaintToLayer();
      row.view->layer()->SetFillsBoundsOpaquely(false);
      moving_.push_back({std::make_unique<views::ViewTracker>(row.view),
                         row.offset, row.fresh});
    }
    slide_.SetSlideDuration(motion::kMove);
    slide_.SetTweenType(gfx::Tween::FAST_OUT_SLOW_IN_3);
    slide_.Show();
    Apply();
  }
  ~RowsMotion() override { Stop(); }

  // views::AnimationDelegateViews:
  void AnimationProgressed(const gfx::Animation* animation) override {
    Apply();
  }
  void AnimationEnded(const gfx::Animation* animation) override { Stop(); }

 private:
  struct Moving {
    std::unique_ptr<views::ViewTracker> row;
    int offset;
    bool fresh;
  };

  void Apply() {
    const float t = slide_.GetCurrentValue();
    for (const Moving& moving : moving_) {
      views::View* row = moving.row->view();
      if (!row || !row->layer()) {
        continue;
      }
      gfx::Transform transform;
      transform.Translate(0, moving.offset * (1 - t));
      row->layer()->SetTransform(transform);
      if (moving.fresh) {
        row->layer()->SetOpacity(t);
      }
    }
    // The folders' cards follow (FolderCardsBackground).
    list_->SchedulePaint();
  }

  void Stop() {
    for (const Moving& moving : std::exchange(moving_, {})) {
      if (views::View* row = moving.row->view(); row && row->layer()) {
        row->DestroyLayer();
      }
    }
    list_->SchedulePaint();
  }

  const raw_ptr<views::View> list_;
  std::vector<Moving> moving_;
  gfx::SlideAnimation slide_{this};
};

// The sidebar's width while the library shows, and on its way there and back:
// the page follows, and the user's own width is kept.
class SidebarView::LibrarySlide : public views::AnimationDelegateViews {
 public:
  LibrarySlide(BrowserView* browser_view, views::View* region)
      : views::AnimationDelegateViews(region),
        browser_view_(browser_view),
        region_(region) {
    slide_.SetSlideDuration(base::Milliseconds(240));
    slide_.SetTweenType(gfx::Tween::FAST_OUT_SLOW_IN);
  }

  bool is_animating() const { return slide_.is_animating(); }
  int target() const { return target_; }

  void Show(int target, bool animate) {
    from_ = region_->width();
    target_ = target;
    slide_.Reset(animate ? 0 : 1);
    slide_.Show();
    Apply();
  }
  void Hide(int back) {
    from_ = back;
    slide_.Hide();
    Apply();
  }

  // views::AnimationDelegateViews:
  void AnimationProgressed(const gfx::Animation* animation) override {
    Apply();
  }
  void AnimationEnded(const gfx::Animation* animation) override { Apply(); }

 private:
  void Apply() {
    const bool off = !slide_.is_animating() && !slide_.IsShowing();
    region_->SetProperty(kSidebarWidthKey,
                         off ? 0
                             : gfx::Tween::IntValueBetween(
                                   slide_.GetCurrentValue(), from_, target_));
    region_->InvalidateLayout();
    browser_view_->InvalidateLayout();
  }

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<views::View> region_;
  int from_ = 0;
  int target_ = 0;
  gfx::SlideAnimation slide_{this};
};

SidebarView::SidebarView(
    BrowserView* browser_view,
    tabs::VerticalTabStripStateController* state_controller,
    views::View* host)
    : browser_view_(browser_view),
      state_controller_(state_controller),
      controller_(std::make_unique<SpacesController>(browser_view->browser())) {
  header_ = AddChildView(
      std::make_unique<SidebarHeader>(browser_view, state_controller, host));
  hide_ = std::make_unique<SidebarHide>(browser_view, host, this,
                                        controller_->profile()->GetPrefs());
  library_slide_ = std::make_unique<LibrarySlide>(browser_view, host);
  webkit_hosts_ =
      std::make_unique<WebKitHosts>(browser_view, controller_.get(), host);
  hide_->SetKeepOpenCallback(base::BindRepeating(
      [](const SidebarView* self) {
        return self->dragging_ || BroMenu::IsShowing() ||
               views::MenuController::GetActiveInstance() ||
               (self->command_bar_ && self->command_bar_->IsShowing()) ||
               self->library_;
      },
      base::Unretained(this)));
  // The sidebar's button goes to the page's bar, or comes back.
  hide_->SetChangedCallback(base::BindRepeating(
      [](SidebarView* self) {
        self->RefreshPageBars();
        self->header_->InvalidateLayout();
      },
      base::Unretained(this)));
  header_->SetSidebarButtonCallback(base::BindRepeating(
      &SidebarView::ToggleSidebar, base::Unretained(this)));
  command_bar_ = std::make_unique<CommandBar>(browser_view, controller_.get());
  // The address field's right end: the reading mode's book (when the page
  // has an article), then the ad blocker's shield.
  {
    auto trailing = std::make_unique<views::BoxLayoutView>();
    trailing->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    trailing->AddChildView(std::make_unique<ReaderButton>(controller_.get()));
    trailing->AddChildView(std::make_unique<AdblockShield>(controller_.get()));
    header_->SetAddressTrailingView(std::move(trailing));
  }
  header_->SetAddressClickCallback(base::BindRepeating(
      [](BrowserView* browser_view, CommandBar* command_bar,
         views::View* field) {
        if (PageBar* bar = PageBar::ActiveIn(browser_view)) {
          bar->EditAddress();
        } else {
          command_bar->ShowAt(field);
        }
      },
      base::Unretained(browser_view), base::Unretained(command_bar_.get())));
  SetCommandHandler(browser_view->browser(),
                    base::BindRepeating(&SidebarView::RunCommand,
                                        base::Unretained(this)));
  lookout_ = std::make_unique<Lookout>(browser_view, controller_.get());
  swipe_ = std::make_unique<SpaceSwipe>(this);
  AddPreTargetHandler(swipe_.get());
  SetLookoutHandler(browser_view->browser(),
                    base::BindRepeating(&Lookout::Open,
                                        base::Unretained(lookout_.get())));
  SetSpaceSearchRewriter(
      base::BindRepeating(&SpacesController::SpaceSearchUrl));
  // Development aid (screenshots, regression checks): open it at startup,
  // with --bro-show-command-bar=<query> to search something.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-show-command-bar")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<CommandBar> bar, std::u16string query) {
              if (bar) {
                bar->set_keep_open(true);
                bar->Show(/*current_page=*/false);
                bar->SetQuery(query);
              }
            },
            command_bar_->GetWeakPtr(),
            base::UTF8ToUTF16(
                command_line->GetSwitchValueASCII("bro-show-command-bar"))),
        base::Seconds(3));
  }
  // Development aid: --bro-show-resources[=seconds] opens the resources
  // dashboard (kept open for screenshots), after 10 s.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-show-resources")) {
    int seconds = 10;
    base::StringToInt(command_line->GetSwitchValueASCII("bro-show-resources"),
                      &seconds);
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<CommandBar> bar) {
              if (bar) {
                bar->set_keep_open(true);
                bar->ShowResources();
              }
            },
            command_bar_->GetWeakPtr()),
        base::Seconds(seconds));
  }
  // Development aid: --bro-show-layouts=S[:query] opens the layouts (kept
  // open for screenshots) after S seconds, the query typed.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-show-layouts")) {
    const std::string value =
        command_line->GetSwitchValueASCII("bro-show-layouts");
    const size_t colon = value.find(':');
    int seconds = 10;
    base::StringToInt(value.substr(0, colon), &seconds);
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<CommandBar> bar, std::u16string query) {
              if (bar) {
                bar->set_keep_open(true);
                bar->ShowLayouts();
                bar->SetQuery(query);
              }
            },
            command_bar_->GetWeakPtr(),
            colon == std::string::npos
                ? std::u16string()
                : base::UTF8ToUTF16(value.substr(colon + 1))),
        base::Seconds(seconds));
  }
  // Development aid: --bro-folder-drag-test=ROW:TO:before|after drags the
  // folder at list row ROW next to list row TO, after 5 s.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-folder-drag-test")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SidebarView> self, std::string test) {
              std::vector<std::string> parts = base::SplitString(
                  test, ":", base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
              size_t from = 0;
              size_t to = 0;
              if (!self || parts.size() != 3 ||
                  !base::StringToSizeT(parts[0], &from) ||
                  !base::StringToSizeT(parts[1], &to) ||
                  from >= self->list_->children().size() ||
                  to >= self->list_->children().size()) {
                return;
              }
              auto* folder =
                  views::AsViewClass<FolderRow>(self->list_->children()[from]);
              if (!folder) {
                return;
              }
              const gfx::Rect bounds =
                  self->list_->children()[to]->GetBoundsInScreen();
              const gfx::Point point(bounds.CenterPoint().x(),
                                     parts[2] == "before" ? bounds.y() + 4
                                                          : bounds.bottom() - 4);
              self->OnFolderDragged(folder, point);
              self->OnFolderDropped(folder, point);
            },
            weak_factory_.GetWeakPtr(),
            command_line->GetSwitchValueASCII("bro-folder-drag-test")),
        base::Seconds(5));
  }
  // Development aid: --bro-space-drag-test=FROM:TO drags pastille FROM over
  // pastille TO after 4 s.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-space-drag-test")) {
    std::vector<std::string> parts = base::SplitString(
        command_line->GetSwitchValueASCII("bro-space-drag-test"), ":",
        base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
    size_t from = 0;
    size_t to = 0;
    if (parts.size() == 2 && base::StringToSizeT(parts[0], &from) &&
        base::StringToSizeT(parts[1], &to)) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<SidebarView> self, size_t from, size_t to) {
                if (self) {
                  self->space_bar_->DragForTest(from, to);
                }
              },
              weak_factory_.GetWeakPtr(), from, to),
          base::Seconds(4));
    }
  }
  // Development aid (screenshots):
  // Development aid: --bro-screen-preview-test shows the full screen
  // preview on this window's screen after 10 s (wshot BroScreenPreview).
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          "bro-screen-preview-test")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SidebarView> self) {
              if (self && self->GetWidget()) {
                ShowScreenPreview(
                    self->GetWidget(),
                    display::Screen::Get()
                        ->GetDisplayNearestWindow(
                            self->GetWidget()->GetNativeWindow())
                        .id());
              }
            },
            weak_factory_.GetWeakPtr()),
        base::Seconds(10));
  }
  // --bro-show-space-menu[=icon|color|favorites|search|delete]
  // opens the Space menu (on that page) after 4 s; --bro-rename-space-test
  // starts renaming the Space.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-show-space-menu") ||
      command_line->HasSwitch("bro-rename-space-test")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SidebarView> self, bool rename, std::string page) {
              if (!self) {
                return;
              }
              if (rename) {
                self->space_title_->StartRename();
              } else {
                self->space_title_->ShowMenuAt(page);
              }
            },
            weak_factory_.GetWeakPtr(),
            command_line->HasSwitch("bro-rename-space-test"),
            command_line->GetSwitchValueASCII("bro-show-space-menu")),
        base::Seconds(4));
  }
  // The onboarding, at the first launch, as soon as the window is there
  // (it hides it).
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<SidebarView> self) {
            if (self && self->GetWidget()) {
              MaybeShowOnboardingAtFirstRun(self->controller_.get(),
                                            self->GetWidget());
            }
          },
          weak_factory_.GetWeakPtr()),
      base::TimeDelta());
  // After an update, what it brings, once the window is there to see.
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<SidebarView> self) {
            if (self && self->GetWidget() && self->GetWidget()->IsVisible() &&
                TakeNewsToShow(self->controller_->profile())) {
              self->RunCommand(IDC_BRO_NEWS);
            }
          },
          weak_factory_.GetWeakPtr()),
      base::Milliseconds(1500));
  // Development aid: --bro-event-test=SCRIPT sends real macOS events to the
  // window (see dev_events.h); times count from 1 s after start-up.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-event-test")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SidebarView> self, std::string script) {
              if (self && self->GetWidget()) {
                RunEventTest(self->GetWidget(), script);
              }
            },
            weak_factory_.GetWeakPtr(),
            command_line->GetSwitchValueASCII("bro-event-test")),
        base::Seconds(1));
  }
  // Development aid: --bro-snapshot=PATH paints the window (and its popups)
  // into PATH after 7 s (--bro-snapshot-delay=S seconds), even with the
  // screen locked or asleep; a video PiP window into PATH-pip.png, its
  // popups into PATH-pip-menu.png.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-snapshot")) {
    int delay = 7;
    base::StringToInt(command_line->GetSwitchValueASCII("bro-snapshot-delay"),
                      &delay);
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SidebarView> self, base::FilePath path) {
              if (self && self->GetWidget()) {
                SaveWidgetSnapshot(self->GetWidget(), path);
              }
              if (content::WebContents* pip =
                      PictureInPictureWindowManager::GetInstance()
                          ->GetWebContents()) {
                if (content::VideoOverlayWindow* window =
                        content::PictureInPictureWindowController::
                            GetOrCreateVideoPictureInPictureController(pip)
                                ->GetWindowForTesting()) {
                  auto* widget = static_cast<VideoOverlayWindowViews*>(window);
                  SaveWidgetSnapshot(widget,
                                     path.InsertBeforeExtensionASCII("-pip"));
                  // Its popups (the screens menu) lie outside it.
                  for (views::Widget* child :
                       views::Widget::GetAllChildWidgets(
                           widget->GetNativeView())) {
                    if (child != widget && child->IsVisible()) {
                      SaveWidgetSnapshot(
                          child, path.InsertBeforeExtensionASCII("-pip-menu"));
                    }
                  }
                }
              }
            },
            weak_factory_.GetWeakPtr(),
            command_line->GetSwitchValuePath("bro-snapshot")),
        base::Seconds(delay));
  }
  // Development aid (screenshots): --bro-show-row-menu=N opens the context
  // menu of the list's row N (0: first) after 5 s (or
  // --bro-show-row-menu-delay), or of favorite N with
  // --bro-row-menu-in-favorites.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-show-row-menu")) {
    int row = 0;
    base::StringToInt(command_line->GetSwitchValueASCII("bro-show-row-menu"),
                      &row);
    int delay = 5;  // --bro-show-row-menu-delay=S
    base::StringToInt(
        command_line->GetSwitchValueASCII("bro-show-row-menu-delay"), &delay);
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SidebarView> self, size_t row) {
              if (!self || (row >= self->list_->children().size() &&
                            !base::CommandLine::ForCurrentProcess()->HasSwitch(
                                "bro-row-menu-in-favorites"))) {
                return;
              }
              views::View* view = self->list_->children()[row];
              if (base::CommandLine::ForCurrentProcess()->HasSwitch(
                      "bro-row-menu-in-favorites")) {
                if (row >= self->favorites_->children().size()) {
                  return;
                }
                view = self->favorites_->children()[row];
              }
              view->ShowContextMenu(view->GetBoundsInScreen().CenterPoint(),
                                    ui::mojom::MenuSourceType::kMouse);
            },
            weak_factory_.GetWeakPtr(), static_cast<size_t>(row)),
        base::Seconds(delay));
  }
  // Development aid (screenshots): --bro-show-today-menu opens the
  // divider's menu (pinned sites and today's tabs) after 4 s.
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          "bro-show-today-menu")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SidebarView> self) {
              if (!self) {
                return;
              }
              auto it = std::ranges::find(self->row_keys_, "d:clean");
              if (it == self->row_keys_.end()) {
                return;
              }
              views::View* header =
                  self->list_->children()[it - self->row_keys_.begin()];
              header->ShowContextMenu(
                  header->GetBoundsInScreen().CenterPoint(),
                  ui::mojom::MenuSourceType::kMouse);
            },
            weak_factory_.GetWeakPtr()),
        base::Seconds(4));
  }
  // Development aid: --bro-split-test[=N] splits the active tab with its
  // neighbor in the sidebar after 3 s, then with more tabs up to N pages
  // (3: three columns; 4: 2 × 2). --bro-split-remove-test=I takes page I
  // out of the split 3 s later, --bro-split-close-test=I closes it.
  if (base::CommandLine::ForCurrentProcess()->HasSwitch("bro-split-test")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpacesController> controller) {
              if (!controller) {
                return;
              }
              const std::vector<tabs::TabInterface*> tabs =
                  controller->VisibleTabs();
              auto it = std::ranges::find(tabs, controller->ActiveTab());
              if (it == tabs.end() || tabs.size() < 2) {
                return;
              }
              tabs::TabInterface* other =
                  it == tabs.begin() ? *(it + 1) : *(it - 1);
              controller->SplitTabs(other, *it);
              size_t pages = 2;
              base::StringToSizeT(
                  base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                      "bro-split-test"),
                  &pages);
              for (tabs::TabInterface* tab : controller->VisibleTabs()) {
                std::vector<tabs::TabInterface*> split =
                    controller->SplitTabsOf(controller->ActiveTab());
                if (split.size() >= pages) {
                  break;
                }
                if (!controller->CanJoinSplit(tab)) {
                  continue;
                }
                if (pages == 3) {
                  controller->JoinSplit(tab, split.back(), SplitSide::kRight);
                } else {
                  // Under the first page, then under the last.
                  controller->JoinSplit(
                      tab, split.size() == 2 ? split.front() : split.back(),
                      SplitSide::kBottom);
                }
              }
            },
            controller_->GetWeakPtr()),
        base::Seconds(3));
    for (const char* flag :
         {"bro-split-remove-test", "bro-split-close-test"}) {
      size_t page = 0;
      if (!base::StringToSizeT(
              base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                  flag),
              &page)) {
        continue;
      }
      const bool close = std::string_view(flag) == "bro-split-close-test";
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<SpacesController> controller, size_t page,
                 bool close) {
                if (!controller) {
                  return;
                }
                std::vector<tabs::TabInterface*> split =
                    controller->SplitTabsOf(controller->ActiveTab());
                if (page >= split.size()) {
                  return;
                }
                if (close) {
                  controller->CloseTab(split[page]);
                } else {
                  controller->RemoveFromSplit(split[page]);
                }
              },
              controller_->GetWeakPtr(), page, close),
          base::Seconds(6));
    }
  }
  // Development aid: --bro-window-test moves the active tab to a new window
  // after 3 s; --bro-window-test=N sends it to screen N.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-window-test")) {
    int screen = 0;
    base::StringToInt(command_line->GetSwitchValueASCII("bro-window-test"),
                      &screen);
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpacesController> controller, int screen) {
              if (!controller || !controller->ActiveTab()) {
                return;
              }
              if (screen > 0) {
                controller->SendToScreen(controller->ActiveTab(), screen - 1);
              } else {
                controller->MoveToNewWindow(controller->ActiveTab());
              }
            },
            controller_->GetWeakPtr(), screen),
        base::Seconds(3));
  }
  // Development aid: --bro-pip-window-test[=seconds] presses the PiP
  // window's "new window" button after 20 s (open a PiP before); with
  // --bro-pip-fullscreen, its "full screen on this screen" button.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-pip-window-test")) {
    int seconds = 20;
    base::StringToInt(
        command_line->GetSwitchValueASCII("bro-pip-window-test"), &seconds);
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, base::BindOnce([] {
          auto* pip = PictureInPictureWindowManager::GetInstance();
          if (pip->GetWebContents()) {
            OpenPipVideoInNewWindow(
                pip->GetWebContents(),
                pip->GetPictureInPictureWindowBoundsInScreen().value_or(
                    gfx::Rect()),
                base::CommandLine::ForCurrentProcess()->HasSwitch(
                    "bro-pip-fullscreen"));
          }
        }),
        base::Seconds(seconds));
  }
  // Development aid: --bro-other-window-test, in the first window only:
  // after 4 s the active tab leaves for a new window (on the other screen,
  // or the right half of this one); after 7 s row 0 is dragged onto it
  // (dropped 3 s later); after 12 s both windows' tabs are logged. With
  // =list, row 0 is dropped before the first row of the other window's
  // list instead.
  static bool other_window_test_started = false;
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          "bro-other-window-test") &&
      !other_window_test_started) {
    other_window_test_started = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SidebarView> self) {
              SpacesController* controller =
                  self ? self->controller_.get() : nullptr;
              BrowserWindowInterface* second =
                  controller ? controller->MoveToNewWindow(
                                   controller->ActiveTab())
                             : nullptr;
              if (!second) {
                return;
              }
              const std::vector<display::Display> screens =
                  SpacesController::Screens();
              const gfx::Rect here =
                  self->GetWidget()->GetWindowBoundsInScreen();
              gfx::Rect there;
              if (screens.size() > 1) {
                there = screens[controller->CurrentScreen() == 0 ? 1 : 0]
                            .work_area();
              } else {
                there = gfx::Rect(here.CenterPoint().x(), here.y(),
                                  here.width() / 2, here.height());
                self->GetWidget()->SetBounds(gfx::Rect(
                    here.x(), here.y(), here.width() / 2, here.height()));
              }
              second->GetWindow()->SetBounds(there);
              base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
                  FROM_HERE,
                  base::BindOnce(
                      [](base::WeakPtr<SidebarView> self,
                         base::WeakPtr<BrowserWindowInterface> second) {
                        if (!self || !second) {
                          return;
                        }
                        gfx::Point point =
                            second->GetWindow()->GetBounds().CenterPoint();
                        SidebarView* other = ForWindow(second.get());
                        if (other &&
                            base::CommandLine::ForCurrentProcess()
                                    ->GetSwitchValueASCII(
                                        "bro-other-window-test") == "list") {
                          for (views::View* child : other->list_->children()) {
                            if (views::IsViewClass<SidebarTabRow>(child)) {
                              const gfx::Rect bounds =
                                  child->GetBoundsInScreen();
                              point = gfx::Point(bounds.CenterPoint().x(),
                                                 bounds.y() + 4);
                              break;
                            }
                          }
                        }
                        self->RunDragTest(base::StringPrintf(
                            "0:at:%d:%d", point.x(), point.y()));
                      },
                      self, second->GetWeakPtr()),
                  base::Seconds(3));
              const base::WeakPtr<BrowserWindowInterface> first =
                  self->browser_view_->browser()->GetWeakPtr();
              base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
                  FROM_HERE,
                  base::BindOnce(&LogWindowsForTest, first,
                                 second->GetWeakPtr()),
                  base::Seconds(8));
              LogWindowsForTest(first, second->GetWeakPtr());
            },
            weak_factory_.GetWeakPtr()),
        base::Seconds(4));
  }
  // Development aid: --bro-pip-leave-test[=seconds] leaves the window as if
  // for another app after 12 s (excluding the shown site first with
  // --bro-pip-exclude-test), then logs whether a PiP opened, and comes back
  // (not with --bro-pip-stay).
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-pip-leave-test")) {
    int seconds = 12;
    base::StringToInt(
        command_line->GetSwitchValueASCII("bro-pip-leave-test"), &seconds);
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpacesController> controller) {
              if (!controller || !controller->ActiveTab()) {
                return;
              }
              content::WebContents* contents =
                  controller->ActiveTab()->GetContents();
              if (base::CommandLine::ForCurrentProcess()->HasSwitch(
                      "bro-pip-exclude-test")) {
                SetAutoPipExcluded(profiles::BroProfileOf(contents),
                                   contents->GetLastCommittedURL(), true);
              }
              LOG(WARNING) << "Bro pip-leave-test: page "
                           << contents->GetLastCommittedURL()
                           << (controller->StateOf(controller->ActiveTab())
                                       .audible
                                   ? " sonore"
                                   : " muette");
              controller->WindowLeft(/*force=*/true);
              base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
                  FROM_HERE,
                  base::BindOnce(
                      [](base::WeakPtr<SpacesController> controller) {
                        auto* pip = PictureInPictureWindowManager::GetInstance();
                        LOG(WARNING) << "Bro pip-leave-test: PiP "
                                     << (pip->IsInPictureInPicture() ? "ouvert"
                                                                     : "fermé");
                        if (base::CommandLine::ForCurrentProcess()->HasSwitch(
                                "bro-pip-stay")) {
                          return;
                        }
                        if (controller) {
                          controller->WindowReturnedForTest();
                        }
                        base::SequencedTaskRunner::GetCurrentDefault()
                            ->PostDelayedTask(
                                FROM_HERE, base::BindOnce([] {
                                  LOG(WARNING)
                                      << "Bro pip-leave-test: au retour, PiP "
                                      << (PictureInPictureWindowManager::
                                                  GetInstance()
                                                      ->IsInPictureInPicture()
                                              ? "ouvert"
                                              : "fermé");
                                }),
                                base::Seconds(2));
                      },
                      controller),
                  base::Seconds(3));
            },
            controller_->GetWeakPtr()),
        base::Seconds(seconds));
  }
  // Development aid: --bro-swipe-test=DX[:hold] swipes DX points sideways
  // (as a trackpad's scroll events) at 12 s; ":hold" keeps the fingers down.
  if (const std::string swipe =
          base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
              "bro-swipe-test");
      !swipe.empty()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SidebarView> self, std::string swipe) {
              int dx = 0;
              if (!self || !base::StringToInt(
                               swipe.substr(0, swipe.find(':')), &dx)) {
                return;
              }
              auto send = [&](float x, ui::EventMomentumPhase phase) {
                ui::ScrollEvent event(ui::EventType::kScroll,
                                      gfx::PointF(100, 300),
                                      gfx::PointF(100, 300),
                                      base::TimeTicks::Now(), 0, x, 0, x, 0,
                                      2, phase);
                self->swipe_->OnScrollEvent(&event);
              };
              send(0, ui::EventMomentumPhase::MAY_BEGIN);
              for (int i = 0; i < 10; ++i) {
                send(dx / 10.0f, ui::EventMomentumPhase::NONE);
              }
              if (!swipe.ends_with(":hold")) {
                send(0, ui::EventMomentumPhase::END);
              }
              LOG(ERROR) << "Bro swipe-test: " << dx << " -> "
                         << self->controller_->active_space().name;
            },
            weak_factory_.GetWeakPtr(), swipe),
        base::Seconds(12));
  }
  // Development aid: --bro-run-commands=ID,ID... runs Bro's commands through
  // Chromium's command controller (as their shortcuts do), 2 s apart from 4 s.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-run-commands")) {
    int delay = 4;  // --bro-run-commands-delay=S to start later.
    base::StringToInt(
        command_line->GetSwitchValueASCII("bro-run-commands-delay"), &delay);
    for (std::string_view id : base::SplitStringPiece(
             command_line->GetSwitchValueASCII("bro-run-commands"), ",",
             base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
      int command = 0;
      if (base::StringToInt(id, &command)) {
        base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
            FROM_HERE,
            base::BindOnce(
                [](base::WeakPtr<BrowserWindowInterface> browser,
                   int command) {
                  if (browser) {
                    chrome::ExecuteCommand(browser.get(), command);
                  }
                },
                browser_view->browser()->GetWeakPtr(), command),
            base::Seconds(delay));
        delay += 2;
      }
    }
  }
  // Development aid: --bro-drag-test=FROM:TO drags the FROM-th tab row of the
  // list (from 0) to TO: "row:N:before", "row:N:after", "row:N:onto",
  // "pinned", "topic:N" (the N-th group's title),
  // "zone:left|right|top|bottom|center", "page:I:SIDE" (page I of the
  // shown split), "fav:I" (favorite I), "favzone" (the favorites' place);
  // shown at 6 s, dropped at 9 s.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-drag-test")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&SidebarView::RunDragTest, weak_factory_.GetWeakPtr(),
                       command_line->GetSwitchValueASCII("bro-drag-test")),
        base::Seconds(6));
  }
  favorites_ = AddChildView(std::make_unique<FavoritesGrid>(controller_.get()));
  // Development aid: --bro-favorite-group-test puts every tab of a
  // favorite's site into it, after 10 s.
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          "bro-favorite-group-test")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpacesController> c) {
              if (!c) {
                return;
              }
              for (tabs::TabInterface* tab : c->VisibleTabs()) {
                for (const spaces::Favorite& favorite : c->favorites()) {
                  if (c->CanGroupIntoFavorite(favorite.id, tab) &&
                      net::registry_controlled_domains::SameDomainOrHost(
                          GURL(favorite.url),
                          tab->GetContents()->GetLastCommittedURL(),
                          net::registry_controlled_domains::
                              INCLUDE_PRIVATE_REGISTRIES)) {
                    c->GroupIntoFavorite(favorite.id, tab);
                    break;
                  }
                }
              }
            },
            controller_->GetWeakPtr()),
        base::Seconds(10));
  }
  // Development aid: --bro-forget-site-test=S forgets the active tab's site
  // after S seconds (forget_site.h).
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-forget-site-test")) {
    int seconds = 10;
    base::StringToInt(
        command_line->GetSwitchValueASCII("bro-forget-site-test"), &seconds);
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpacesController> c) {
              if (c && c->ActiveTab()) {
                const GURL url =
                    c->ActiveTab()->GetContents()->GetLastCommittedURL();
                LOG(ERROR) << "Bro forget-site-test: " << url.spec();
                c->ForgetSite(url);
              }
            },
            controller_->GetWeakPtr()),
        base::Seconds(seconds));
  }
  // Development aid: --bro-favorite-move-test=I:J drags favorite I's tile
  // onto favorite J's with the mouse (pressed at 6 s, moved, released at
  // 9 s).
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-favorite-move-test")) {
    const std::vector<std::string> parts = base::SplitString(
        command_line->GetSwitchValueASCII("bro-favorite-move-test"), ":",
        base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
    size_t from = 0, to = 0;
    if (parts.size() == 2 && base::StringToSizeT(parts[0], &from) &&
        base::StringToSizeT(parts[1], &to)) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<SidebarView> self, size_t from, size_t to) {
                if (!self || from >= self->favorites_->children().size() ||
                    to >= self->favorites_->children().size()) {
                  return;
                }
                views::View* tile = self->favorites_->children()[from];
                gfx::Point target =
                    self->favorites_->children()[to]->bounds().CenterPoint();
                views::View::ConvertPointToTarget(self->favorites_, tile,
                                                  &target);
                const gfx::Point start = tile->GetLocalBounds().CenterPoint();
                const base::TimeTicks now = base::TimeTicks::Now();
                auto event = [&](ui::EventType type, gfx::Point at) {
                  return ui::MouseEvent(type, at, at, now,
                                        ui::EF_LEFT_MOUSE_BUTTON,
                                        ui::EF_LEFT_MOUSE_BUTTON);
                };
                tile->OnMousePressed(event(ui::EventType::kMousePressed, start));
                for (int step = 1; step <= 4; ++step) {
                  const gfx::Point at = start + gfx::ScaleToRoundedPoint(
                      gfx::Point() + (target - start), step / 4.0f)
                      .OffsetFromOrigin();
                  tile->OnMouseDragged(
                      event(ui::EventType::kMouseDragged, at));
                }
                tile->OnMouseReleased(event(ui::EventType::kMouseReleased,
                                            target));
              },
              weak_factory_.GetWeakPtr(), from, to),
          base::Seconds(6));
    }
  }
  // Development aid: --bro-new-folder-test makes a pinned folder (the
  // header's "+") at 4 s, then a subfolder in it at 6 s.
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          "bro-new-folder-test")) {
    for (int seconds : {4, 6}) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<SpacesController> c, bool sub) {
                if (!c) {
                  return;
                }
                const spaces::PinnedTree& pinned = c->active_space().pinned;
                c->NewFolder(sub && !pinned.empty() ? pinned.front().id
                                                    : std::string());
              },
              controller_->GetWeakPtr(), seconds == 6),
          base::Seconds(seconds));
    }
  }
  // Development aid: --bro-rename-tab-test opens the name of today's first
  // tab for editing at 5 s; =NAME names it so.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-rename-tab-test")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SidebarView> self, std::string name) {
              if (!self) {
                return;
              }
              for (views::View* child : self->list_->children()) {
                auto* row = views::AsViewClass<SidebarTabRow>(child);
                if (!row || !row->spec().entry_id.empty() || !row->tab()) {
                  continue;
                }
                if (name.empty()) {
                  row->StartRename();
                } else {
                  self->controller_->RenameTab(row->tab(),
                                               base::UTF8ToUTF16(name));
                }
                return;
              }
            },
            weak_factory_.GetWeakPtr(),
            command_line->GetSwitchValueASCII("bro-rename-tab-test")),
        base::Seconds(5));
  }
  StartLayoutTest(controller_.get());
  // Development aid: --bro-arc-import-test imports from Arc after 4 s and
  // logs what came in.
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          "bro-arc-import-test")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpacesController> c) {
              if (!c) {
                return;
              }
              c->ImportFromArc(base::BindOnce(
                  [](std::optional<SpacesController::ArcImportResult> r) {
                    if (!r) {
                      LOG(ERROR) << "Bro arc-import-test: Arc introuvable";
                      return;
                    }
                    LOG(ERROR) << "Bro arc-import-test: " << r->spaces
                               << " Spaces, " << r->pinned << " épinglés, "
                               << r->favorites << " favoris";
                  }));
            },
            controller_->GetWeakPtr()),
        base::Seconds(4));
  }
  // Development aid: --bro-partition-test=URL opens URL#perso in the first
  // Space at 4 s, URL#travail in the second at 7 s, then URL#perso2 in the
  // first again at 10 s (pages log what they find; see separate Spaces).
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-partition-test")) {
    const std::string url =
        command_line->GetSwitchValueASCII("bro-partition-test");
    for (auto [seconds, space, hash] :
         {std::tuple(4, 0, "perso"), std::tuple(7, 1, "travail"),
          std::tuple(10, 0, "perso2")}) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<SpacesController> c, size_t space, GURL url) {
                if (!c || space >= c->spaces().size()) {
                  return;
                }
                c->ActivateSpace(c->spaces()[space].id);
                c->OpenInNewTab(url);
                // A page just opened has none before it.
                base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
                    FROM_HERE,
                    base::BindOnce(
                        [](base::WeakPtr<SpacesController> c) {
                          if (tabs::TabInterface* tab =
                                  c ? c->ActiveTab() : nullptr) {
                            LOG(ERROR) << "Bro partition-test: "
                                       << tab->GetContents()->GetVisibleURL()
                                       << " back "
                                       << tab->GetContents()
                                              ->GetController()
                                              .CanGoBack();
                          }
                        },
                        c),
                    base::Seconds(2));
              },
              controller_->GetWeakPtr(), static_cast<size_t>(space),
              GURL(url + "#" + hash)),
          base::Seconds(seconds));
    }
  }

  // Development aid: --bro-profile-test=STEPS, one step each 4 s from 8 s on:
  // "new:I" (the Space I gets a new profile), "set:I:ID" (the profile ID; ""
  // the common one), "space:I" (shown), "add" (a new Space), "delete" (the
  // last profile), "close" (the shown tab), "reopen" (the last closed). Each logs the tabs, with their Space and profile.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-profile-test")) {
    int seconds = 8;
    for (const std::string& step : base::SplitString(
             command_line->GetSwitchValueASCII("bro-profile-test"), ",",
             base::KEEP_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(&SidebarView::RunProfileTest,
                         weak_factory_.GetWeakPtr(), step),
          base::Seconds(seconds));
      seconds += 4;
    }
  }

  // Development aid: --bro-open-only starts with the open tabs filter on.
  open_only_ =
      base::CommandLine::ForCurrentProcess()->HasSwitch("bro-open-only");
  space_title_ = AddChildView(std::make_unique<SpaceTitle>(
      controller_.get(), base::BindRepeating(
                             [](SidebarView* self) {
                               self->open_only_ = !self->open_only_;
                               self->Refresh();
                             },
                             base::Unretained(this))));

  scroll_ = AddChildView(std::make_unique<views::ScrollView>());
  scroll_->SetBackgroundColor(std::nullopt);
  scroll_->SetHorizontalScrollBarMode(
      views::ScrollView::ScrollBarMode::kDisabled);
  scroll_->SetDrawOverflowIndicator(false);
  scroll_->SetVerticalScrollBar(CreateSidebarScrollBar());
  list_ = scroll_->SetContents(std::make_unique<views::View>());
  list_->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets::TLBR(2, 4, 4, 4)));
  list_->SetPaintToLayer();
  list_->layer()->SetFillsBoundsOpaquely(false);

  space_bar_ = AddChildView(std::make_unique<SpaceBar>(
      controller_.get(),
      base::BindRepeating(&SpaceTitle::ShowMenuAbove,
                          space_title_->GetWeakPtr()),
      base::BindRepeating(&AddMenuPage, browser_view->browser()->GetWeakPtr(),
                          controller_->GetWeakPtr())));
  space_bar_->SetAddButton(
      AddChildView(std::make_unique<AddButton>(base::BindRepeating(
          &SpaceBar::ShowAddMenu, base::Unretained(space_bar_.get())))));
  shelf_ = AddChildView(std::make_unique<Shelf>(browser_view, controller_.get()));
  // The PiP player docked here (pip_hook.h): its window finds the card of
  // the sidebar of its page's window.
  pip_dock_ = AddChildView(std::make_unique<PipDockCard>(
      controller_->profile()->GetPrefs(),
      base::BindRepeating(
          [](base::WeakPtr<SpacesController> c) {
            return c ? spaces::AccentColor(c->active_space().hue)
                     : SK_ColorBLUE;
          },
          controller_->GetWeakPtr())));
  McpServer::Get().AttachProfile(controller_->profile());
  SetPipDockFactory(base::BindRepeating(
      [](content::WebContents* contents,
         PipDockClient* client) -> std::unique_ptr<PipDock> {
        tabs::TabInterface* tab =
            contents ? tabs::TabInterface::MaybeGetFromContents(contents)
                     : nullptr;
        SidebarView* sidebar =
            tab ? SidebarView::ForWindow(tab->GetBrowserWindowInterface())
                : nullptr;
        return sidebar ? sidebar->pip_dock_->Attach(client) : nullptr;
      }));
  update_notice_ = AddChildView(std::make_unique<UpdateNotice>(browser_view));
  UpdateChecker::Get().Start();
  StartAdblockLists(controller_->profile());
  auto* downloads = AddChildView(
      std::make_unique<DownloadsButton>(browser_view, controller_.get()));
  downloads_button_ = downloads;
  downloads->SetLibrary(
      base::BindRepeating(&SidebarView::ToggleLibrary,
                          base::Unretained(this)),
      base::BindRepeating(
          [](SidebarView* self) {
            if (self->library_) {
              self->library_->RefreshLater();
            }
          },
          base::Unretained(this)));
  bottom_left_ = AddChildView(std::make_unique<views::View>());
  bottom_left_->SetUseDefaultFillLayout(true);
  auto* extensions_row = AddChildView(std::make_unique<ExtensionsRow>(
      base::BindRepeating(
          [](SidebarView* self) {
            self->controller_->OpenInNewTab(GURL(kChromeWebStoreUrl));
          },
          base::Unretained(this))));
  extensions_row_ = extensions_row;
  bottom_right_ = extensions_row->host();
  extensions_toggle_ = AddChildView(std::make_unique<ExtensionsToggle>(
      base::BindRepeating(
          [](SidebarView* self) {
            PrefService* prefs = self->controller_->profile()->GetPrefs();
            prefs->SetBoolean(spaces::kExtensionsRowPref,
                              !prefs->GetBoolean(spaces::kExtensionsRowPref));
            self->InvalidateLayout();
          },
          base::Unretained(this)),
      base::BindRepeating(
          [](base::WeakPtr<SpacesController> c) {
            BroMenu::Page page;
            if (!c) {
              return page;
            }
            page.items.push_back(
                {.text = Tr(u"Ajouter des extensions"),
                 .icon = Icon::kPlus,
                 .run = base::BindRepeating(
                     [](base::WeakPtr<SpacesController> c) {
                       if (c) {
                         c->OpenInNewTab(GURL(kChromeWebStoreUrl));
                       }
                     },
                     c)});
            page.items.push_back(
                {.text = Tr(u"Gérer les extensions"),
                 .icon = Icon::kExtensions,
                 .run = base::BindRepeating(
                     [](base::WeakPtr<SpacesController> c) {
                       if (c) {
                         c->OpenInNewTab(GURL("chrome://extensions"));
                       }
                     },
                     c)});
            return page;
          },
          controller_->GetWeakPtr())));
  header_->SetBottomHosts(bottom_left_, bottom_right_);
  // Drag and drop's insertion line: last, on its own layer, over the list.
  drop_line_ = AddChildView(std::make_unique<views::View>());
  drop_line_->SetPaintToLayer();
  drop_line_->layer()->SetFillsBoundsOpaquely(false);
  drop_line_->SetCanProcessEventsWithinSubtree(false);
  drop_line_->SetVisible(false);
  drop_overlay_ = std::make_unique<DropZoneOverlay>(browser_view);
  drag_ghost_ = std::make_unique<DragGhost>(browser_view);
  // Split pages' strips (made from Chromium's contents containers).
  SetSplitStripFactory(&PageBar::Create);
  header_->SetAdoptedCallback(base::BindRepeating(
      &SidebarView::RefreshPageBars, base::Unretained(this)));
  header_->SetLoanCallback(base::BindRepeating(
      [](SidebarView* self) { self->InvalidateLayout(); },
      base::Unretained(this)));
  // Lent toolbar buttons pick their colors against the toolbar background.
  views::SetCascadingColorProviderColor(this, views::kCascadingBackgroundColor,
                                        kColorToolbar);

  Sidebars().push_back(this);
  tips_ = std::make_unique<Tips>(this, controller_->profile()->GetPrefs());
  controller_subscription_ = controller_->RegisterOnChanged(
      base::BindRepeating(&SidebarView::Refresh, base::Unretained(this)));
  collapse_subscription_ = state_controller_->RegisterOnCollapseChanged(
      base::BindRepeating(
          [](SidebarView* self, tabs::VerticalTabStripCollapseState) {
            self->Refresh();
          },
          base::Unretained(this)));
}

SidebarView::~SidebarView() {
  std::erase(Sidebars(), this);
  focus_.reset();
  hide_.reset();
  RemovePreTargetHandler(swipe_.get());
  swipe_.reset();
  SetCommandHandler(browser_view_->browser(), CommandHandler());
  SetLookoutHandler(browser_view_->browser(), LookoutHandler());
  // It redraws the list as it goes: gone while the list is still there.
  rows_motion_.reset();
  lookout_.reset();
  command_bar_.reset();
  drop_overlay_.reset();
  other_window_overlay_.reset();
  drag_ghost_.reset();
  drop_folder_ = nullptr;
  drop_row_ = nullptr;
  drop_topic_ = nullptr;
  drop_line_ = nullptr;
  // Rows and pastilles point at the controller: delete them before it.
  controller_subscription_ = {};
  collapse_subscription_ = {};
  header_ = nullptr;
  favorites_ = nullptr;
  space_title_ = nullptr;
  scroll_ = nullptr;
  list_ = nullptr;
  space_bar_->SetAddButton(nullptr);
  space_bar_ = nullptr;
  shelf_ = nullptr;
  pip_dock_ = nullptr;
  update_notice_ = nullptr;
  bottom_left_ = nullptr;
  bottom_right_ = nullptr;
  extensions_row_ = nullptr;
  extensions_toggle_ = nullptr;
  extensions_pinner_.reset();
  // It points at the downloads button: gone first.
  if (library_) {
    RemoveChildViewT(library_.ExtractAsDangling());
  }
  downloads_button_ = nullptr;
  RemoveAllChildViews();
}

// static
SidebarView* SidebarView::ForWindow(BrowserWindowInterface* window) {
  BrowserView* view =
      window ? BrowserView::GetBrowserViewForBrowser(window) : nullptr;
  for (SidebarView* sidebar : Sidebars()) {
    if (view && sidebar->browser_view_ == view) {
      return sidebar;
    }
  }
  return nullptr;
}

void SidebarView::OnToolbarInitialized(ToolbarView* toolbar) {
  header_->OnToolbarInitialized(toolbar);
  RefreshPageBars();
}

void SidebarView::RefreshPageBars() {
  if (MultiContentsView* pages = browser_view_->multi_contents_view()) {
    for (ContentsContainerView* page : pages->contents_container_views()) {
      page->BroUpdateStrip();
    }
  }
}

void SidebarView::SetCaptionButtonWidth(int width) {
  header_->SetCaptionButtonWidth(width);
}

bool SidebarView::IsPositionInWindowCaption(const gfx::Point& point) const {
  if (const views::View* add = space_bar_->add_button();
      add->GetVisible() && add->bounds().Contains(point)) {
    return false;
  }
  if (header_->bounds().Contains(point)) {
    gfx::Point in_header = point;
    views::View::ConvertPointToTarget(this, header_, &in_header);
    return header_->IsPositionInWindowCaption(in_header);
  }
  if (library_ && library_->bounds().Contains(point)) {
    // Its button, and what stays under its card.
    for (const views::View* view :
         {static_cast<views::View*>(downloads_button_),
          static_cast<views::View*>(shelf_),
          static_cast<views::View*>(update_notice_),
          static_cast<views::View*>(pip_dock_)}) {
      if (view->GetVisible() && view->bounds().Contains(point)) {
        return false;
      }
    }
    return library_->IsCaptionAt(point - library_->bounds().OffsetFromOrigin());
  }
  if (space_title_->bounds().Contains(point)) {
    return space_title_->IsCaptionAt(point - space_title_->bounds().OffsetFromOrigin());
  }
  // Rows and pastilles are clickable; the empty space around them drags.
  if (shelf_->HasContent() && shelf_->bounds().Contains(point)) {
    return false;
  }
  if (downloads_button_->GetVisible() &&
      downloads_button_->bounds().Contains(point)) {
    return false;
  }
  // The update card and "Ajouter des extensions" are clicked too.
  for (const views::View* view :
       {static_cast<views::View*>(update_notice_),
        static_cast<views::View*>(extensions_row_),
        static_cast<views::View*>(pip_dock_)}) {
    if (view && view->GetVisible() && view->bounds().Contains(point)) {
      return false;
    }
  }
  if (extensions_toggle_->GetVisible() &&
      extensions_toggle_->bounds().Contains(point)) {
    return false;
  }
  for (const views::View* parent : {static_cast<views::View*>(list_.get()),
                                    static_cast<views::View*>(space_bar_),
                                    static_cast<views::View*>(favorites_),
                                    static_cast<views::View*>(bottom_left_),
                                    static_cast<views::View*>(bottom_right_)}) {
    if (!parent->GetVisible()) {
      continue;
    }
    for (const views::View* child : parent->children()) {
      gfx::Point in_child = point;
      views::View::ConvertPointToTarget(this, child, &in_child);
      if (child->GetVisible() && child->HitTestPoint(in_child)) {
        return false;
      }
    }
  }
  return !scroll_->bounds().Contains(point) ||
         list_->GetPreferredSize().height() < scroll_->height();
}

void SidebarView::Layout(PassKey) {
  const bool compact = IsCompact();
  // While its width goes to the library's or back, what it shows keeps the
  // width it ends with.
  const int width =
      !library_slide_ || !library_slide_->is_animating() ? this->width()
      : library_
          ? std::max(this->width(), library_slide_->target())
          : std::min(this->width(), state_controller_->GetUncollapsedWidth());
  // Floating, the sidebar sits kSidebarFloatMargin into the window: its
  // header goes up to stay in line with the window buttons.
  int y = hide_ && hide_->IsFloating() ? -kSidebarFloatMargin : 0;
  const int header_height =
      header_->GetPreferredSize(views::SizeBounds(width, {})).height();
  // The library takes its place too: out above the window rather than hidden,
  // which would give the toolbar's views back.
  header_->SetBounds(0, library_ ? y - header_height : y, width, header_height);
  y += header_height;

  favorites_->SetVisible(!library_);
  scroll_->SetVisible(!library_);
  const int favorites_height =
      favorites_->GetPreferredSize(views::SizeBounds(width, {})).height();
  favorites_->SetBounds(0, y, width, favorites_height);
  y += favorites_height;

  space_title_->SetVisible(!compact && !library_);
  if (!compact) {
    space_title_->SetBounds(0, y, width, SpaceTitle::kHeight);
    y += SpaceTitle::kHeight;
  }
  // Bottom bar: lent toolbar views at both ends, pastilles in between.
  const int bar_y = height() - kSpaceBarHeight;
  bottom_left_->SetVisible(!compact && !library_);
  space_bar_->SetVisible(!library_);
  // In the page's bar, the extensions leave this one.
  const bool extensions_here = !header_->lends();
  const bool extensions_row = !compact && !library_ && extensions_here &&
                              controller_->profile()->GetPrefs()->GetBoolean(
                                  spaces::kExtensionsRowPref);
  extensions_row_->SetVisible(extensions_row);
  if (extensions_row) {
    const ToolbarActionsModel* actions =
        ToolbarActionsModel::Get(controller_->active_profile());
    static_cast<ExtensionsRow*>(extensions_row_.get())
        ->SetEmpty(!actions || actions->action_ids().empty());
  }
  extensions_toggle_->SetVisible(!compact && !library_ && extensions_here);
  space_bar_->add_button()->SetVisible(!compact && !library_);
  auto* toggle = static_cast<ExtensionsToggle*>(extensions_toggle_.get());
  toggle->SetOn(extensions_row);
  toggle->set_accent(spaces::AccentColor(controller_->active_space().hue));
  int bar_left = 0;
  int bar_right = width;
  if (!compact) {
    // Design: the downloads button, 28 px, 10 px in (its badge beyond);
    // then the pinned actions, within their share (Chromium's animated
    // layouts size themselves on the room they were last given: none,
    // before a button was pinned).
    downloads_button_->SetVisible(true);
    // With the library, at the foot of its column.
    downloads_button_->SetBounds(
        library_ ? (LibraryPanel::kColumnWidth - DownloadsButton::kSize) / 2
                 : 8,
        bar_y + (kSpaceBarHeight - DownloadsButton::kSize) / 2,
        DownloadsButton::kSize, DownloadsButton::kSize);
    const int pinned_x = 8 + DownloadsButton::kSize;
    const gfx::Size left = bottom_left_->GetPreferredSize(
        views::SizeBounds(width / 3 - pinned_x, kSpaceBarHeight));
    const int pinned_width =
        std::max(0, std::min(left.width(), width / 3 - pinned_x));
    bottom_left_->SetBounds(pinned_x,
                            bar_y + (kSpaceBarHeight - left.height()) / 2,
                            pinned_width, left.height());
    const int left_width = pinned_x - 6 + pinned_width;
    // "+", 10 px from the edge, then the grid button, 28 px too, on its left.
    constexpr int kButton = AddButton::kSize;
    const int button_y = bar_y + (kSpaceBarHeight - kButton) / 2;
    int right_x = width - 10 - kButton;
    space_bar_->add_button()->SetBounds(right_x, button_y, kButton, kButton);
    if (extensions_here) {
      right_x -= 2 + kButton;
      extensions_toggle_->SetBounds(right_x, button_y, kButton, kButton);
    }
    const int right_width = width - right_x - 6;
    // Keep the pastilles centered on the sidebar while they fit.
    const int side = std::max(left_width, right_width) + 6;
    bar_left = side;
    bar_right = width - side;
  }
  space_bar_->SetBounds(bar_left, bar_y, std::max(0, bar_right - bar_left),
                        kSpaceBarHeight);
  // With the library, what follows goes under its card, not its column.
  int list_bottom =
      library_ ? height() - tokens::kWebZoneMargin : space_bar_->y();
  // Its edges are the card's: what follows is inset by that margin.
  const int left =
      library_ ? LibraryPanel::kColumnWidth - tokens::kWebZoneMargin : 0;
  const int room = width - left;
  if (extensions_row) {
    // Over the bar, 4 px under what is above (the mockup's).
    extensions_row_->SetBounds(0, list_bottom - ExtensionsRow::kHeight, width,
                               ExtensionsRow::kHeight);
    list_bottom = extensions_row_->y() - 4;
  }
  // The docked PiP player, just above the extensions; collapsed, hidden or
  // floating over the page, the sidebar has no room for it: the window
  // floats meanwhile.
  const bool dock = pip_dock_->HasPlayer() && !compact &&
                    !(hide_ && hide_->IsFloating());
  pip_dock_->SetVisible(dock);
  if (dock) {
    const int card_width = std::max(0, room - 2 * PipDockCard::kMarginX);
    const int card_height = pip_dock_->GetHeightForCardWidth(card_width);
    const int card_bottom =
        (extensions_row ? extensions_row_->y() : list_bottom) -
        (library_ ? 0 : PipDockCard::kMarginBottom);
    pip_dock_->SetBounds(left + PipDockCard::kMarginX,
                         card_bottom - card_height, card_width, card_height);
    list_bottom = pip_dock_->y() - PipDockCard::kMarginTop;
  }
  pip_dock_->SetAvailable(dock);
  if (compact) {
    // Collapsed: the downloads button above the pastilles, while a download
    // is in progress or not seen yet.
    auto* downloads = static_cast<DownloadsButton*>(downloads_button_.get());
    downloads->SetVisible(downloads->IsBusy());
    if (downloads->GetVisible()) {
      downloads->SetBounds((width - DownloadsButton::kSize) / 2,
                           list_bottom - DownloadsButton::kSize - 4,
                           DownloadsButton::kSize, DownloadsButton::kSize);
      list_bottom = downloads->y() - 2;
    }
  }
  if (shelf_->HasContent()) {
    const int shelf_height =
        shelf_->GetPreferredSize(views::SizeBounds(room - 8, {})).height();
    shelf_->SetBounds(left + 4, list_bottom - shelf_height - 2,
                      std::max(0, room - 8), shelf_height);
    list_bottom = shelf_->y();
  } else {
    shelf_->SetBounds(left + 4, list_bottom, std::max(0, room - 8), 0);
  }
  static_cast<UpdateNotice*>(update_notice_.get())->SetCompact(compact);
  if (update_notice_->GetVisible()) {
    // The prototype's update card just above the bottom bar; collapsed, its
    // icon above the pastilles.
    if (compact) {
      update_notice_->SetBounds(
          (width - UpdateNotice::kCompactWidth) / 2,
          list_bottom - UpdateNotice::kCompactHeight - 2,
          UpdateNotice::kCompactWidth, UpdateNotice::kCompactHeight);
    } else {
      update_notice_->SetBounds(
          left + UpdateNotice::kInset, list_bottom - UpdateNotice::kHeight,
          std::max(0, room - 2 * UpdateNotice::kInset), UpdateNotice::kHeight);
    }
    list_bottom = update_notice_->y() - 4;
  }
  if (library_) {
    library_->SetBounds(0, 0, width, height());
    library_->SetCardBottom(list_bottom);
  }
  scroll_->SetBounds(0, y, width, std::max(0, list_bottom - y));
  list_->SetSize(gfx::Size(
      width,
      list_->GetPreferredSize(views::SizeBounds(width, {})).height()));
}

void SidebarView::AddedToWidget() {
  views::View::AddedToWidget();
  hide_->Update();
  if (!focus_) {
    focus_ = std::make_unique<FocusWindow>(browser_view_, hide_.get(),
                                           controller_.get());
  }
  // The window is not shown yet: with the onboarding coming, it never
  // appears before it (it shows when the onboarding closes).
  if (WillShowOnboardingAtFirstRun(controller_->profile())) {
    ConcealWindowForOnboarding(GetWidget(), true);
  }
}

void SidebarView::OnThemeChanged() {
  views::View::OnThemeChanged();
  Refresh();
}

void SidebarView::RunProfileTest(const std::string& step) {
  const std::vector<std::string> parts = base::SplitString(
      step, ":", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL);
  size_t index = 0;
  if (parts.size() > 1) {
    base::StringToSizeT(parts[1], &index);
  }
  index = std::min(index, controller_->spaces().size() - 1);
  const std::string space = controller_->spaces()[index].id;
  if (parts[0] == "new") {
    controller_->SetSpaceProfile(
        space, controller_->AddSpaceProfile(controller_->FreeProfileName(
                   controller_->spaces()[index].name)));
  } else if (parts[0] == "set") {
    controller_->SetSpaceProfile(space, parts.size() > 2 ? parts[2] : "");
  } else if (parts[0] == "space") {
    controller_->ActivateSpace(space);
  } else if (parts[0] == "add") {
    controller_->AddSpace();
  } else if (parts[0] == "close" || parts[0] == "reopen") {
    chrome::ExecuteCommand(browser_view_->browser(), parts[0] == "close"
                                                         ? IDC_CLOSE_TAB
                                                         : IDC_RESTORE_TAB);
  } else if (parts[0] == "delete" && !controller_->SpaceProfiles().empty()) {
    controller_->DeleteSpaceProfile(controller_->SpaceProfiles().back().id);
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<SidebarView> self, const std::string& step) {
            if (!self) {
              return;
            }
            LOG(ERROR) << "Bro profile-test: " << step << ", extensions de \""
                       << profiles::IdOf(self->extensions_profile_) << "\"";
            TabStripModel* model =
                self->browser_view_->browser()->GetTabStripModel();
            for (int i = 0; i < model->count(); ++i) {
              tabs::TabInterface* tab = model->GetTabAtIndex(i);
              LOG(ERROR) << "Bro profile-test:   "
                         << tab->GetContents()->GetVisibleURL().spec().substr(
                                0, 60)
                         << " Space " << self->controller_->SpaceOf(tab)
                         << " profil \""
                         << profiles::IdOf(
                                tab->GetContents()->GetBrowserContext())
                         << "\"";
            }
          },
          weak_factory_.GetWeakPtr(), step),
      base::Seconds(3));
}

void SidebarView::ShowExtensionsOfSpace() {
  Profile* profile = controller_->active_profile();
  if (extensions_profile_ == profile) {
    return;
  }
  // At first the window's own are there.
  const bool first = !extensions_profile_;
  extensions_profile_ = profile;
  extensions_pinner_.reset();
  if (!first || profile != controller_->profile()) {
    header_->ShowExtensionsOf(profile);
  }
  extensions_pinner_ = std::make_unique<ExtensionsPinner>(
      profile,
      base::BindRepeating(
          [](base::WeakPtr<SidebarView> self) {
            if (self) {
              self->InvalidateLayout();
            }
          },
          weak_factory_.GetWeakPtr()));
  InvalidateLayout();
}

void SidebarView::Refresh() {
  // A dragged row must stay where it is until it is dropped.
  if (dragging_) {
    refresh_pending_ = true;
    return;
  }
  if (!GetColorProvider()) {
    return;  // Not in a widget yet; OnThemeChanged() will call back.
  }
  ShowExtensionsOfSpace();
  const spaces::Space& space = controller_->active_space();
  if (library_) {
    tabs::TabInterface* active = controller_->ActiveTab();
    if (state_controller_->IsCollapsed() || space.id != library_space_id_ ||
        (active ? std::optional(active->GetHandle()) : std::nullopt) !=
            library_tab_) {
      CloseLibrary();
    } else {
      library_->RefreshLater();
    }
  }
  // The window material takes the Space's tint (see FrameGradientForSpace),
  // at once.
  // (An ambiance under the pointer in the Space menu shows before it is
  // chosen.)
  const spaces::SpaceTint tint = controller_->tint_preview().value_or(
      spaces::SpaceTint::For(space.hue, space.intensity, space.theme));
  if (browser_view_->GetProperty(kSpaceHueKey) != tint.hue ||
      browser_view_->GetProperty(kSpaceThemeKey) != tint.theme()) {
    browser_view_->SetProperty(kSpaceHueKey, tint.hue);
    browser_view_->SetProperty(kSpaceThemeKey, tint.theme());
    NotifySpaceTintChanged(browser_view_);
  }
  space_title_->SetSpace(space, IsDarkTheme(), open_only_);
  pip_dock_->OnAccentChanged();
  favorites_->Update(IsCompact());
  RebuildRows();
  space_bar_->Rebuild(IsCompact());
  shelf_->SetCompact(IsCompact());

  // Slide the list in from the side of the newly selected pastille.
  if (!shown_space_id_.empty() && shown_space_id_ != space.id) {
    int from = 0, to = 0;
    const auto& all = controller_->spaces();
    for (size_t i = 0; i < all.size(); ++i) {
      if (all[i].id == shown_space_id_) from = static_cast<int>(i);
      if (all[i].id == space.id) to = static_cast<int>(i);
    }
    gfx::Transform start;
    start.Translate((to > from ? 1 : -1) * width() / 3, 0);
    list_->layer()->SetTransform(start);
    list_->layer()->SetOpacity(0.0f);
    views::AnimationBuilder()
        .Once()
        .SetDuration(kSlideDuration)
        .SetTransform(list_.get(), gfx::Transform(), gfx::Tween::EASE_OUT)
        .SetOpacity(list_.get(), 1.0f, gfx::Tween::EASE_OUT);
  }
  shown_space_id_ = space.id;

  // Tabs shown one after the other (the same one again: not a new step).
  if (tabs::TabInterface* active = controller_->ActiveTab();
      active && (shown_tabs_.empty() ||
                 shown_tabs_.back().first != active->GetHandle())) {
    shown_tabs_.emplace_back(active->GetHandle(), base::TimeTicks::Now());
    if (shown_tabs_.size() > 4) {
      shown_tabs_.erase(shown_tabs_.begin());
    }
  }
  tips_timer_.Start(FROM_HERE, base::Milliseconds(1500),
                    base::BindOnce(&SidebarView::CheckTips,
                                   base::Unretained(this)));

  InvalidateLayout();
  SchedulePaint();
}

void SidebarView::ToggleLibrary() {
  if (library_) {
    CloseLibrary();
    return;
  }
  if (IsCompact()) {
    ToggleSidebar();
  }
  const bool hidden = hide_->IsHidden();
  tabs::TabInterface* active = controller_->ActiveTab();
  library_tab_ = active ? std::optional(active->GetHandle()) : std::nullopt;
  library_space_id_ = controller_->active_space().id;
  auto* downloads = static_cast<DownloadsButton*>(downloads_button_.get());
  // Closed after the event that asks for it, often one of its own buttons'.
  // Under the others: its button, and what stays under its card.
  library_ = AddChildViewAt(
      std::make_unique<LibraryPanel>(
          browser_view_, controller_.get(), downloads,
          base::BindRepeating(
              [](base::WeakPtr<SidebarView> self) {
                base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                    FROM_HERE,
                    base::BindOnce(&SidebarView::CloseLibrary, self));
              },
              weak_factory_.GetWeakPtr())),
      0);
  downloads->SetLibraryOpen(true);
  library_slide_->Show(
      std::max(LibraryPanel::kWidth, state_controller_->GetUncollapsedWidth()),
      /*animate=*/!hidden || hide_->IsFloating());
  if (hidden) {
    hide_->Float(true);  // Over the page, as long as it is open.
  }
  DeprecatedLayoutImmediately();
  library_->RequestFocus();
  // In from the left, as the sidebar widens.
  library_->SetPaintToLayer();
  library_->layer()->SetFillsBoundsOpaquely(false);
  gfx::Transform start;
  start.Translate(-14, 0);
  library_->layer()->SetTransform(start);
  library_->layer()->SetOpacity(0.0f);
  views::AnimationBuilder()
      .Once()
      .SetDuration(kSlideDuration)
      .SetTransform(library_.get(), gfx::Transform(),
                    gfx::Tween::FAST_OUT_SLOW_IN_3)
      .SetOpacity(library_.get(), 1.0f, gfx::Tween::EASE_OUT);
}

void SidebarView::CloseLibrary() {
  if (!library_) {
    return;
  }
  const views::FocusManager* focus = GetFocusManager();
  const bool focused =
      focus && focus->GetFocusedView() &&
      library_->Contains(focus->GetFocusedView());
  static_cast<DownloadsButton*>(downloads_button_.get())
      ->SetLibraryOpen(false);
  RemoveChildViewT(library_.ExtractAsDangling());
  library_slide_->Hide(state_controller_->GetUncollapsedWidth());
  if (tabs::TabInterface* active = controller_->ActiveTab();
      focused && active) {
    active->GetContents()->Focus();
  }
  InvalidateLayout();
}

views::View* SidebarView::RowForTab(tabs::TabInterface* tab) const {
  for (views::View* child : list_->children()) {
    if (auto* row = views::AsViewClass<SidebarTabRow>(child);
        row && tab && (row->tab() == tab ||
                       (tab->IsSplit() &&
                        std::ranges::contains(controller_->SplitTabsOf(tab),
                                              row->tab())))) {
      return row;
    }
  }
  return nullptr;
}

views::View* SidebarView::DividerRow() const {
  for (views::View* child : list_->children()) {
    if (views::IsViewClass<SidebarDivider>(child) && child->GetVisible()) {
      return child;
    }
  }
  return nullptr;
}

views::View* SidebarView::NewTabRowView() const {
  for (views::View* child : list_->children()) {
    if (views::IsViewClass<NewTabRow>(child) && child->GetVisible()) {
      return child;
    }
  }
  return nullptr;
}

void SidebarView::OnNewTabClicked() {
  // The third click (in this session): once the command bar is closed, ⌘T.
  static int clicks = 0;
  if (++clicks < 3 || !tips_->CanShow(TipId::kCommandBar)) {
    return;
  }
  ShowCommandBarTip();
}

void SidebarView::ShowCommandBarTip() {
  // After the command bar.
  if (command_bar_->IsShowing()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&SidebarView::ShowCommandBarTip,
                       weak_factory_.GetWeakPtr()),
        base::Milliseconds(500));
    return;
  }
  // The tip is about the shortcut.
  if (shortcuts::ShortcutLabel(IDC_NEW_TAB).empty()) {
    return;
  }
  tips_->Show(TipId::kCommandBar,
              base::BindRepeating(&SidebarView::NewTabRowView,
                                  base::Unretained(this)),
              {.title = Tr(u"Plus vite au clavier"),
               .text = Tr(u"$1 ouvre la même barre, où que vous soyez : "
                          u"tapez une adresse ou une recherche, puis ↵.",
                          {shortcuts::ShortcutLabel(IDC_NEW_TAB)})});
}

void SidebarView::ShowInviteNews() {
  Invites* invites = Invites::ForProfile(controller_->profile());
  if (!invites || invites->news() == Invites::News::kNone ||
      !controller_->profile()->GetPrefs()->GetBoolean(
          spaces::kOnboardingDonePref)) {
    return;
  }
  TipContent content;
  if (invites->news() == Invites::News::kUnlocked) {
    content = {.title = Tr(u"Trois icônes débloquées"),
               .text = Tr(u"Quelqu’un a installé Bro grâce à vous. Merci ! "
                          u"Vos nouvelles icônes sont dans Réglages › "
                          u"Apparence."),
               .action = Tr(u"Choisir une icône"),
               .run = base::BindOnce(
                   [](base::WeakPtr<SpacesController> controller) {
                     if (controller) {
                       ShowBroSettingsAt(controller.get(),
                                         SettingsPage::kAppIcon);
                     }
                   },
                   controller_->GetWeakPtr())};
  } else {
    content = {.title = Tr(u"Bienvenue dans Bro"),
               .text = Tr(u"Votre invitation est prise en compte : la "
                          u"personne qui vous a invité débloque trois icônes. "
                          u"Vous pouvez inviter à votre tour, dans Réglages › "
                          u"Apparence.")};
  }
  if (tips_->ShowNotice(std::move(content))) {
    invites->NewsShown();
  }
}

void SidebarView::CheckTips() {
  if (!tips_ || tips_->IsShowing() || IsCompact() || dragging_ ||
      !GetWidget() || !GetWidget()->IsVisible() || !IsDrawn() ||
      command_bar_->IsShowing()) {
    return;
  }
  ShowInviteNews();
  if (tips_->IsShowing()) {
    return;
  }
  // Development aid: --bro-tips-test=newtab, as if "Nouvel onglet" had been
  // clicked three times (the test's clicks don't reach the list's rows).
  if (static bool clicked = false;
      !clicked && base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                      "bro-tips-test") == "newtab") {
    clicked = true;
    for (int i = 0; i < 3; ++i) {
      OnNewTabClicked();
    }
    return;
  }
  SpacesController* c = controller_.get();
  tabs::TabInterface* active = c->ActiveTab();
  // The user splits alone: no need to say it.
  if (active && active->IsSplit()) {
    tips_->Done(TipId::kSplit);
  }

  // A favorite with several pages, shown: click it again.
  const spaces::Favorite* shown = nullptr;
  for (const spaces::Favorite& f : c->favorites()) {
    if (active && std::ranges::contains(c->SharedTabsForFavorite(f.id),
                                        active)) {
      shown = &f;
    }
  }
  if (shown && !active->IsSplit() &&
      c->SharedTabsForFavorite(shown->id).size() > 1 &&
      favorites_->TileFor(shown->id) &&
      tips_->CanShow(TipId::kFavoritePages)) {
    tips_->Show(TipId::kFavoritePages,
                base::BindRepeating(&FavoritesGrid::TileFor,
                                    base::Unretained(favorites_.get()),
                                    shown->id),
                {.title = Tr(u"Plusieurs pages dans ce favori"),
                 .text = Tr(u"Cliquez encore dessus pour passer à la page "
                            u"suivante. Clic droit : toutes ses pages, à "
                            u"remettre dans l'ordre.")});
    return;
  }

  const std::vector<tabs::TabInterface*> today = c->SharedTodayTabs();

  // Several of today's tabs of a favorite's site: they can go into it.
  if (tips_->CanShow(TipId::kFavoriteGroup)) {
    for (const spaces::Favorite& favorite : c->favorites()) {
      std::vector<tabs::TabHandle> pages;
      for (tabs::TabInterface* tab : today) {
        if (c->CanGroupIntoFavorite(favorite.id, tab) &&
            net::registry_controlled_domains::SameDomainOrHost(
                GURL(favorite.url), tab->GetContents()->GetLastCommittedURL(),
                net::registry_controlled_domains::
                    INCLUDE_PRIVATE_REGISTRIES)) {
          pages.push_back(tab->GetHandle());
        }
      }
      if (pages.size() < 3 || !favorites_->TileFor(favorite.id)) {
        continue;
      }
      tips_->Show(
          TipId::kFavoriteGroup,
          base::BindRepeating(&FavoritesGrid::TileFor,
                              base::Unretained(favorites_.get()), favorite.id),
          {.title = Tr(u"$1 pages ouvertes sur $2",
                       {base::NumberToString16(pages.size()),
                        base::UTF8ToUTF16(favorite.title)}),
           .text = Tr(u"Glissez un onglet sur ce favori pour l'y ranger : il "
                      u"garde ses pages ensemble, un clic passe de l'une à "
                      u"l'autre."),
           .action = Tr(u"Les y ranger"),
           .run = base::BindOnce(
               [](base::WeakPtr<SpacesController> c, std::string id,
                  std::vector<tabs::TabHandle> pages) {
                 for (const tabs::TabHandle& page : pages) {
                   if (c && page.Get() &&
                       c->CanGroupIntoFavorite(id, page.Get())) {
                     c->GroupIntoFavorite(id, page.Get());
                   }
                 }
               },
               c->GetWeakPtr(), favorite.id, pages)});
      return;
    }
  }

  // Back and forth between two tabs (four times in a minute): side by side.
  if (shown_tabs_.size() == 4 && active && !active->IsSplit() &&
      base::TimeTicks::Now() - shown_tabs_.front().second < base::Minutes(1) &&
      shown_tabs_[0].first == shown_tabs_[2].first &&
      shown_tabs_[1].first == shown_tabs_[3].first &&
      shown_tabs_[3].first == active->GetHandle()) {
    tabs::TabInterface* other = shown_tabs_[2].first.Get();
    if (other && c->CanSplit(active, other) && RowForTab(active) &&
        tips_->CanShow(TipId::kSplit)) {
      tips_->Show(
          TipId::kSplit,
          base::BindRepeating(&SidebarView::RowForTab, base::Unretained(this),
                              active),
          {.title = Tr(u"Deux pages à la fois ?"),
           .text = shortcuts::WithShortcut(
               Tr(u"Vous passez souvent de l'une à l'autre : affichez-les "
                  u"côte à côte."),
               IDC_BRO_TOGGLE_SPLIT),
           .action = Tr(u"Côte à côte"),
           .run = base::BindOnce(
               [](base::WeakPtr<SpacesController> c, tabs::TabHandle active,
                  tabs::TabHandle other) {
                 if (c && active.Get() && other.Get() &&
                     c->CanSplit(active.Get(), other.Get())) {
                   c->SplitTabs(active.Get(), other.Get());
                 }
               },
               c->GetWeakPtr(), active->GetHandle(), other->GetHandle())});
      shown_tabs_.clear();
      return;
    }
  }

  // Many of today's tabs: "Ranger" (Apple Intelligence's).
  if (ai::IsSupported() && today.size() >= 12 && DividerRow() &&
      tips_->CanShow(TipId::kTidy)) {
    tips_->Show(TipId::kTidy,
                base::BindRepeating(&SidebarView::DividerRow,
                                    base::Unretained(this)),
                {.title = Tr(u"Beaucoup d'onglets ?"),
                 .text = Tr(u"Ranger les classe par sujet, en un clic. Le "
                            u"bouton apparaît au survol de cette ligne."),
                 .action = Tr(u"Ranger"),
                 .run = base::BindOnce(
                     [](base::WeakPtr<SidebarView> self) {
                       if (self) {
                         self->Tidy(base::DoNothing());
                       }
                     },
                     weak_factory_.GetWeakPtr())});
  }
}

std::vector<views::View*> SidebarView::TodayRows() {
  std::vector<views::View*> rows;
  const auto& children = list_->children();
  if (children.size() != row_keys_.size()) {
    return rows;
  }
  bool today = false;
  for (size_t i = 0; i < children.size(); ++i) {
    const std::string& key = row_keys_[i];
    if (key == "n") {
      today = true;
    } else if (key.starts_with("h:device:")) {
      break;
    } else if (today) {
      rows.push_back(children[i]);
    }
  }
  return rows;
}

void SidebarView::Tidy(base::OnceCallback<void(bool)> done) {
  tips_->Done(TipId::kTidy);
  TidyTodayTabsNow(controller_.get(),
                   base::BindOnce(&SidebarView::OnTidyFound,
                                  weak_factory_.GetWeakPtr(), std::move(done)));
}

void SidebarView::OnTidyFound(base::OnceCallback<void(bool)> done,
                              base::OnceClosure apply) {
  if (!apply) {
    std::move(done).Run(false);
    return;
  }
  tidy_apply_ = std::move(apply);
  tidy_done_ = std::move(done);
  const std::vector<views::View*> rows = TodayRows();
  if (rows.empty() || !gfx::Animation::ShouldRenderRichAnimation()) {
    ApplyTidy();
    return;
  }
  // Today's tabs fade out together...
  views::AnimationBuilder builder;
  builder
      .OnEnded(base::BindOnce(&SidebarView::ApplyTidy,
                              weak_factory_.GetWeakPtr()))
      .OnAborted(base::BindOnce(&SidebarView::ApplyTidy,
                                weak_factory_.GetWeakPtr()));
  views::AnimationSequenceBlock& block =
      builder.Once().SetDuration(base::Milliseconds(140));
  for (views::View* row : rows) {
    if (!row->layer()) {
      row->SetPaintToLayer();
      row->layer()->SetFillsBoundsOpaquely(false);
    }
    block.SetOpacity(row, 0.0f, gfx::Tween::EASE_IN);
  }
}

void SidebarView::ApplyTidy() {
  if (!tidy_apply_) {
    return;
  }
  std::move(tidy_apply_).Run();
  // The rows made again at once, not at the next refresh.
  {
    base::AutoReset<bool> jump(&rows_jump_, true);
    RebuildRows();
  }
  if (tidy_done_) {
    std::move(tidy_done_).Run(true);
  }
  // ...and come back in their new places, one after the other.
  const std::vector<views::View*> rows = TodayRows();
  if (rows.empty() || !gfx::Animation::ShouldRenderRichAnimation()) {
    return;
  }
  std::vector<std::unique_ptr<views::ViewTracker>> trackers;
  for (views::View* row : rows) {
    if (!row->layer()) {
      row->SetPaintToLayer();
      row->layer()->SetFillsBoundsOpaquely(false);
    }
    row->layer()->SetOpacity(0.0f);
    trackers.push_back(std::make_unique<views::ViewTracker>(row));
  }
  // Their layers go once they are back (a row has none at rest).
  auto drop_layers = base::BindRepeating(
      [](const std::vector<std::unique_ptr<views::ViewTracker>>* trackers) {
        for (const auto& tracker : *trackers) {
          if (views::View* row = tracker->view(); row && row->layer()) {
            row->layer()->SetOpacity(1.0f);
            row->DestroyLayer();
          }
        }
      },
      base::Owned(new std::vector<std::unique_ptr<views::ViewTracker>>(
          std::move(trackers))));
  views::AnimationBuilder builder;
  views::AnimationSequenceBlock* block =
      &builder.OnEnded(base::BindOnce(drop_layers))
           .OnAborted(base::BindOnce(drop_layers))
           .Once()
           .SetDuration(base::Milliseconds(220))
           .SetOpacity(rows.front(), 1.0f, gfx::Tween::EASE_OUT);
  for (size_t i = 1; i < rows.size(); ++i) {
    block = &block->At(base::Milliseconds(std::min<size_t>(i, 12) * 22))
                 .SetDuration(base::Milliseconds(220))
                 .SetOpacity(rows[i], 1.0f, gfx::Tween::EASE_OUT);
  }
}

void SidebarView::MoveRows(const std::map<std::string, int>& from) {
  // Their new places, now.
  const int width = list_->width();
  list_->SetSize(gfx::Size(
      width, list_->GetPreferredSize(views::SizeBounds(width, {})).height()));
  list_->DeprecatedLayoutImmediately();
  std::vector<RowsMotion::Row> rows;
  // The row above, where it starts from: new ones come out of it.
  int above = 0;
  const auto& children = list_->children();
  for (size_t i = 0; i < children.size(); ++i) {
    views::View* row = children[i];
    const auto it = from.find(RowIdentity(row_keys_[i]));
    const bool fresh = it == from.end();
    if (!fresh) {
      above = it->second;
    }
    const int offset =
        fresh ? std::clamp(above - row->y(), -kRowsFarthest, kRowsFarthest)
              : it->second - row->y();
    if (offset != 0 || fresh) {
      rows.push_back({row, offset, fresh});
    }
  }
  // Not a list all made anew (a window opening, its tabs coming back).
  const size_t fresh = std::ranges::count(rows, true, &RowsMotion::Row::fresh);
  if (rows.empty() || fresh > kRowsMostNew || fresh == children.size()) {
    return;
  }
  rows_motion_ = std::make_unique<RowsMotion>(list_, rows);
}

void SidebarView::RebuildRows() {
  const bool compact = IsCompact();

  // Describe the list as keys first: when they match the rows already there
  // (only titles, favicons or the active tab changed), update in place.
  struct Item {
    std::string key;
    base::OnceCallback<std::unique_ptr<views::View>()> make;
  };
  std::vector<Item> items;
  auto tab_key = [](tabs::TabInterface* tab) {
    return tab ? base::NumberToString(tab->GetHandle().raw_value())
               : std::string("-");
  };
  auto add_row = [&](RowSpec spec, tabs::TabInterface* tab) {
    items.push_back(
        {(spec.split ? "s:" : "r:") + spec.entry_id + ":" + tab_key(tab) +
             ":" + base::NumberToString(spec.indent),
         base::BindOnce(
             [](SpacesController* c, RowSpec spec)
                 -> std::unique_ptr<views::View> {
               return std::make_unique<SidebarTabRow>(c, std::move(spec));
             },
             controller_.get(), std::move(spec))});
  };
  auto add_tab = [&](tabs::TabInterface* tab, int indent) {
    RowSpec spec;
    spec.tab = tab->GetHandle();
    spec.entry_id =
        spaces::GetTabValue(tab->GetHandle(), spaces::kPinnedKey).value_or("");
    spec.indent = indent;
    add_row(std::move(spec), tab);
  };
  // A split is one row, where its first page would be; its other pages are
  // not listed again.
  std::set<tabs::TabInterface*> listed;
  auto add_tab_or_split = [&](tabs::TabInterface* tab) {
    if (listed.contains(tab)) {
      return;
    }
    const std::vector<tabs::TabInterface*> split =
        controller_->SplitTabsOf(tab);
    if (split.empty()) {
      add_tab(tab, 0);
      return;
    }
    listed.insert(split.begin(), split.end());
    RowSpec spec;
    spec.tab = split.front()->GetHandle();
    spec.split = true;
    add_row(std::move(spec), split.front());
  };
  auto add_entry = [&](const spaces::PinnedEntry& entry, int indent) {
    tabs::TabInterface* tab = controller_->SharedTabForEntry(entry.id);
    RowSpec spec;
    if (tab) {
      spec.tab = tab->GetHandle();
    }
    spec.entry_id = entry.id;
    spec.indent = indent;
    add_row(std::move(spec), tab);
  };

  if (open_only_) {
    // "Ouverts": every open tab of the Space, pinned or not, in one list.
    for (tabs::TabInterface* tab : controller_->SharedVisibleTabs()) {
      add_tab_or_split(tab);
    }
  } else {
    // Pinned sites and folders, nested folders indented.
    auto add_entries = [&](auto& self, const spaces::PinnedTree& entries,
                           int indent) -> void {
      for (const spaces::PinnedEntry& entry : entries) {
        if (!entry.is_folder()) {
          add_entry(entry, indent);
          continue;
        }
        items.push_back(
            {"f:" + entry.id + (entry.expanded ? ":open:" : ":closed:") +
                 base::NumberToString(indent),
             base::BindOnce(
                 [](SpacesController* c, std::string id,
                    int indent) -> std::unique_ptr<views::View> {
                   return std::make_unique<FolderRow>(c, std::move(id),
                                                      indent);
                 },
                 controller_.get(), entry.id, indent)});
        if (entry.expanded) {
          self(self, entry.children, indent + 1);
        }
      }
    };
    add_entries(add_entries, controller_->active_space().pinned, 0);
    // No section titles (as Arc): the line between pinned sites and today's
    // tabs shows "Nettoyer" under the pointer, its right click the sections'
    // menu.
    if (compact) {
      items.push_back(
          {"d", base::BindOnce([]() -> std::unique_ptr<views::View> {
             return std::make_unique<SidebarDivider>();
           })});
    } else {
      items.push_back(
          {"d:clean",
           base::BindOnce(
               [](SpacesController* c, base::WeakPtr<SidebarView> self)
                   -> std::unique_ptr<views::View> {
                 return std::make_unique<SidebarDivider>(
                     base::BindRepeating(&SpacesController::CleanToday,
                                         base::Unretained(c)),
                     base::BindRepeating(&SidebarView::Tidy, self),
                     SectionsMenu(c->GetWeakPtr()), c);
               },
               controller_.get(), weak_factory_.GetWeakPtr())});
    }
    items.push_back(
        {"n", base::BindOnce(
                  [](base::WeakPtr<CommandBar> bar,
                     base::WeakPtr<SidebarView> self)
                      -> std::unique_ptr<views::View> {
                    // The command bar, as ⌘T.
                    return std::make_unique<NewTabRow>(base::BindRepeating(
                        [](base::WeakPtr<CommandBar> bar,
                           base::WeakPtr<SidebarView> self) {
                          if (bar) {
                            bar->Show(/*current_page=*/false);
                          }
                          if (self) {
                            self->OnNewTabClicked();
                          }
                        },
                        bar, self));
                  },
                  command_bar_->GetWeakPtr(), weak_factory_.GetWeakPtr())});
    // "Ranger"'s groups: a title over each (not in the compact sidebar).
    // Each group once, its tabs together, after the tabs of no group, even
    // when the list has them apart (windows restored one after the other):
    // the list then follows.
    const std::vector<tabs::TabInterface*> today =
        controller_->SharedTodayTabs();
    std::vector<tabs::TabInterface*> in_groups;
    std::vector<std::string> topics;
    for (tabs::TabInterface* tab : today) {
      const std::string topic = controller_->TopicOf(tab);
      if (topic.empty()) {
        in_groups.push_back(tab);
      } else if (!std::ranges::contains(topics, topic)) {
        topics.push_back(topic);
      }
    }
    for (const std::string& topic : topics) {
      for (tabs::TabInterface* tab : today) {
        if (controller_->TopicOf(tab) == topic) {
          in_groups.push_back(tab);
        }
      }
    }
    if (in_groups != today) {
      controller_->OrderTopicsSoon();
    }
    std::string topic_shown;
    for (tabs::TabInterface* tab : in_groups) {
      if (listed.contains(tab)) {
        continue;
      }
      const std::string topic = controller_->TopicOf(tab);
      if (!compact && topic != topic_shown && !topic.empty()) {
        items.push_back(
            {"g:" + topic + ":" + tab_key(tab),
             base::BindOnce(
                 [](SpacesController* c, std::string topic)
                     -> std::unique_ptr<views::View> {
                   return std::make_unique<TopicHeader>(c, std::move(topic));
                 },
                 controller_.get(), topic)});
      }
      topic_shown = topic;
      add_tab_or_split(tab);
    }
    // The other devices' tabs in this Space (iCloud sync): their header's
    // "3 onglets" lists them.
    sync::BroSyncService* sync =
        compact ? nullptr
                : sync::BroSyncService::ForProfile(controller_->profile());
    for (const sync::BroSyncService::RemoteDevice& device :
         sync ? sync->OtherDevices()
              : std::vector<sync::BroSyncService::RemoteDevice>()) {
      const size_t count = std::ranges::count_if(
          device.tabs, [&](const sync::BroSyncService::RemoteTab& tab) {
            return tab.space_id == controller_->active_space().id;
          });
      if (count == 0) {
        continue;
      }
      items.push_back(
          {"h:device:" + device.id + ":" + base::NumberToString(count),
           base::BindOnce(
               [](SpacesController* c, std::string id, std::u16string name,
                  size_t count) -> std::unique_ptr<views::View> {
                 return std::make_unique<SectionHeader>(
                     Tr(u"Sur $1", {name}),
                     Tr(u"$1 onglets", {base::NumberToString16(count)}),
                     Tr(u"Les onglets ouverts sur $1", {name}),
                     base::RepeatingClosure(),
                     DeviceTabsMenu(c->GetWeakPtr(), id), c);
               },
               controller_.get(), device.id, device.name, count)});
    }
  }

  std::vector<std::string> keys;
  for (const Item& item : items) {
    keys.push_back(item.key);
  }
  std::optional<std::map<std::string, int>> rows_from;
  if (keys != row_keys_) {
    // Where they are, to go on from there.
    if (!row_keys_.empty() && !rows_jump_ && !compact &&
        shown_space_id_ == controller_->active_space().id && IsDrawn() &&
        row_keys_.size() == list_->children().size() &&
        !gfx::Animation::PrefersReducedMotion()) {
      rows_from.emplace();
      for (size_t i = 0; i < row_keys_.size(); ++i) {
        const views::View* row = list_->children()[i];
        rows_from->emplace(RowIdentity(row_keys_[i]),
                           row->y() + std::lround(RowOffset(row)));
      }
    }
    rows_motion_.reset();
    // Its titles go with the rows.
    drop_topic_ = nullptr;
    list_->RemoveAllChildViews();
    for (Item& item : items) {
      list_->AddChildView(std::move(item.make).Run());
    }
    row_keys_ = std::move(keys);
  }

  for (views::View* child : list_->children()) {
    if (auto* row = views::AsViewClass<SidebarTabRow>(child)) {
      row->set_drag_delegate(this);
      tabs::TabInterface* tab = row->spec().tab ? row->spec().tab->Get()
                                                : nullptr;
      bool active = tab && controller_->IsActiveTab(tab);
      if (row->spec().split) {
        active = std::ranges::any_of(
            controller_->SplitTabsOf(tab),
            [&](tabs::TabInterface* t) { return controller_->IsActiveTab(t); });
      }
      row->Update(active, compact);
    } else if (auto* folder = views::AsViewClass<FolderRow>(child)) {
      folder->set_drag_delegate(this);
      folder->Update(compact);
    } else if (auto* new_tab = views::AsViewClass<NewTabRow>(child)) {
      new_tab->SetCompact(compact);
    }
  }
  // Folders as cards (not in the compact sidebar): 8 px between a card and
  // what is around it (a card's 4 px of padding counted), the rows on it
  // with their backgrounds 4 px in.
  const std::vector<std::pair<views::View*, views::View*>> cards =
      compact ? std::vector<std::pair<views::View*, views::View*>>()
              : FolderCards(list_);
  {
    const auto& children = list_->children();
    size_t card = 0;
    bool in_card = false;
    bool after_card = false;
    for (size_t i = 0; i < children.size(); ++i) {
      views::View* child = children[i];
      const bool starts = card < cards.size() && cards[card].first == child;
      int top = 0;
      if (starts) {
        // Under the tabs switch (4 px under it, 2 px of the list's): 8 px.
        top = i == 0 ? 6 : after_card ? 16 : 12;
        in_card = true;
      } else if (after_card) {
        // The line under the pinned sites: 10 px under the card, as under
        // a row.
        top = views::IsViewClass<SidebarDivider>(child) ? 4 : 12;
      }
      child->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(top, 0, 0, 0));
      if (auto* row = views::AsViewClass<SidebarTabRow>(child)) {
        row->SetInCard(in_card);
      } else if (auto* folder = views::AsViewClass<FolderRow>(child)) {
        folder->SetInCard(in_card);
      }
      after_card = false;
      if (in_card && cards[card].second == child) {
        in_card = false;
        after_card = true;
        ++card;
      }
    }
  }
  if (compact) {
    list_->SetBackground(nullptr);
  } else if (!list_->GetBackground()) {
    list_->SetBackground(std::make_unique<FolderCardsBackground>());
  }
  list_->InvalidateLayout();
  list_->SchedulePaint();
  if (rows_from) {
    MoveRows(*rows_from);
  }

  // A folder just made: its name, ready to type (once laid out).
  if (const std::string id = controller_->TakeEntryToRename(); !id.empty()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<SidebarView> self, std::string id) {
                         if (!self) {
                           return;
                         }
                         for (views::View* child : self->list_->children()) {
                           if (auto* folder =
                                   views::AsViewClass<FolderRow>(child);
                               folder && folder->folder_id() == id) {
                             self->scroll_->ScrollRectToVisible(
                                 folder->bounds());
                             folder->StartRename();
                           }
                         }
                       },
                       weak_factory_.GetWeakPtr(), id));
  }
}

const spaces::Space* SidebarView::SwipeNeighbor(float dx) const {
  const auto& all = controller_->spaces();
  const std::string& id = controller_->active_space().id;
  for (size_t i = 0; i < all.size(); ++i) {
    if (all[i].id != id) {
      continue;
    }
    if (dx < 0 && i + 1 < all.size()) {
      return &all[i + 1];
    }
    if (dx > 0 && i > 0) {
      return &all[i - 1];
    }
  }
  return nullptr;
}

void SidebarView::FollowSwipe(float dx) {
  if (!list_ || !list_->layer()) {
    return;
  }
  // Without a Space on that side, the list resists (a rubber band).
  const float offset = SwipeNeighbor(dx) ? dx : dx / 4;
  gfx::Transform transform;
  transform.Translate(offset, 0);
  list_->layer()->SetTransform(transform);
  list_->layer()->SetOpacity(
      1.0f - std::min(0.6f, std::abs(offset) / std::max(1, width())));
}

void SidebarView::EndSwipe(float dx) {
  if (!list_ || !list_->layer()) {
    return;
  }
  const spaces::Space* neighbor = SwipeNeighbor(dx);
  if (neighbor && std::abs(dx) > width() / 4.0f) {
    // Update() slides the new Space's list in from that side.
    controller_->ActivateSpace(neighbor->id);
    return;
  }
  views::AnimationBuilder()
      .Once()
      .SetDuration(kSlideDuration)
      .SetTransform(list_.get(), gfx::Transform(), gfx::Tween::EASE_OUT)
      .SetOpacity(list_.get(), 1.0f, gfx::Tween::EASE_OUT);
}

void SidebarView::WheelSpace(float dx) {
  if (const spaces::Space* neighbor = SwipeNeighbor(dx)) {
    controller_->ActivateSpace(neighbor->id);
    return;
  }
  // The swipe's rubber band, briefly.
  FollowSwipe(dx > 0 ? 48 : -48);
  EndSwipe(0);
}

void SidebarView::TryNews(const std::string& name) {
  static constexpr auto kPages =
      base::MakeFixedFlatMap<std::string_view, SettingsPage>(
          {{"appearance", SettingsPage::kAppearance},
           {"assistants", SettingsPage::kAssistants},
           {"filters", SettingsPage::kFilters},
           {"icloud", SettingsPage::kICloud},
           {"icon", SettingsPage::kAppIcon},
           {"import", SettingsPage::kImport},
           {"intelligence", SettingsPage::kIntelligence},
           {"shortcuts", SettingsPage::kShortcuts}});
  static constexpr auto kCommands =
      base::MakeFixedFlatMap<std::string_view, int>(
          {{"address", IDC_FOCUS_LOCATION},
           {"capture", IDC_BRO_CAPTURE},
           {"command", IDC_BRO_COMMAND_BAR},
           {"focus", IDC_BRO_FOCUS},
           {"layouts", IDC_BRO_LAYOUTS},
           {"little", IDC_BRO_LITTLE_BRO},
           {"resources", IDC_BRO_RESOURCES},
           {"settings", IDC_BRO_SETTINGS},
           {"split", IDC_BRO_TOGGLE_SPLIT}});
  if (const auto page = kPages.find(name); page != kPages.end()) {
    ShowBroSettingsAt(controller_.get(), page->second);
    return;
  }
  if (const auto command = kCommands.find(name); command != kCommands.end()) {
    chrome::ExecuteCommand(browser_view_->browser(), command->second);
    return;
  }
  if (name == "library") {
    if (!library_) {
      ToggleLibrary();
    }
    return;
  }
  // The others are in the sidebar.
  if (IsCompact() || hide_->IsHidden()) {
    ToggleSidebar();
  }
  if (name == "gradient") {
    space_title_->ShowMenuAt("color");
  } else if (name == "plus") {
    space_bar_->ShowAddMenu();
  } else if (name == "eye") {
    open_only_ = !open_only_;
    Refresh();
  }
}

bool SidebarView::RunCommand(int command_id) {
  tabs::TabInterface* active = controller_->ActiveTab();
  switch (command_id) {
    case IDC_BRO_COMMAND_BAR:
      tips_->Done(TipId::kCommandBar);
      command_bar_->Show(/*current_page=*/false);
      return true;
    case IDC_BRO_SLEEP_BACKGROUND_TABS:
      controller_->SleepBackgroundTabs();
      return true;
    case IDC_BRO_TOGGLE_SPLIT:
      tips_->Done(TipId::kSplit);
      controller_->ToggleSplitWithRecent();
      return true;
    case IDC_BRO_CLEAN_TODAY:
      controller_->CleanToday();
      return true;
    case IDC_BRO_MOVE_TO_NEW_WINDOW:
      controller_->MoveToNewWindow(active);
      return true;
    case IDC_BRO_LITTLE_BRO:
      OpenNewLittleBro(controller_.get());
      return true;
    case IDC_BRO_NEW_SPACE:
      controller_->AddSpace();
      return true;
    case IDC_BRO_RESOURCES:
      command_bar_->ShowResources();
      return true;
    case IDC_BRO_ONBOARDING:
      ShowOnboarding(controller_->profile(), GetWidget());
      return true;
    case IDC_BRO_NEWS:
      ShowNews(
          controller_->profile(), GetWidget(),
          base::BindOnce(&SidebarView::TryNews, weak_factory_.GetWeakPtr()));
      return true;
    case IDC_BRO_SETTINGS:
      ShowBroSettings(controller_.get());
      return true;
    case IDC_BRO_HISTORY:
      command_bar_->ShowHistory();
      return true;
    case IDC_BRO_CAPTURE:
      StartCapture(browser_view_);
      return true;
    case IDC_BRO_MINI_PLAYER:
      if (active) {
        VideoPip::For(active->GetContents())->Toggle();
      }
      return true;
    case IDC_BRO_LAYOUTS:
      command_bar_->ShowLayouts();
      return true;
    case IDC_BRO_FOCUS:
      if (focus_) {
        focus_->Toggle();
      }
      return true;
    case IDC_BRO_READER:
      ToggleReaderMode(controller_.get());
      return true;
    case IDC_TOGGLE_VERTICAL_TABS_COLLAPSE:
      ToggleSidebar();
      return true;
    case IDC_BOOKMARK_THIS_TAB:
      // ⌘D: Bro pins the tab (its Spaces menu's "Épingler l'onglet").
      controller_->PinActiveTab();
      return true;
    case IDC_BRO_TOGGLE_TOOLBAR: {
      PrefService* prefs = controller_->profile()->GetPrefs();
      prefs->SetBoolean(spaces::kPageToolbarPref,
                        !prefs->GetBoolean(spaces::kPageToolbarPref));
      return true;
    }
    case IDC_BRO_TOGGLE_DEV_MODE: {
      const GURL url =
          active ? active->GetContents()->GetVisibleURL() : GURL();
      PrefService* prefs = controller_->profile()->GetPrefs();
      SetDevMode(prefs, url, !IsDevModeOn(prefs, url));
      return true;
    }
    case IDC_FOCUS_LOCATION:
      if (PageBar* bar = PageBar::ActiveIn(browser_view_)) {
        bar->EditAddress();
        return true;
      }
      // The address field is in the sidebar: the hidden one comes in first;
      // Chromium then focuses the field.
      hide_->Float(true);
      return false;
  }
  if (command_id >= IDC_BRO_LAYOUT_1 && command_id <= IDC_BRO_LAYOUT_9) {
    // None saved at that number yet: the layouts, to save one.
    if (!RestoreLayoutAt(controller_.get(), command_id - IDC_BRO_LAYOUT_1)) {
      command_bar_->ShowLayouts();
    }
    return true;
  }
  if (command_id >= IDC_BRO_FULLSCREEN_ON_SCREEN_1 &&
      command_id <= IDC_BRO_FULLSCREEN_ON_SCREEN_9) {
    controller_->SendToScreenFullscreen(
        active, command_id - IDC_BRO_FULLSCREEN_ON_SCREEN_1);
    return true;
  }
  if (command_id >= IDC_BRO_SEND_TO_SCREEN_1 &&
      command_id <= IDC_BRO_SEND_TO_SCREEN_9) {
    controller_->SendToScreen(active, command_id - IDC_BRO_SEND_TO_SCREEN_1);
    return true;
  }
  // ⌃1…9, the next Space…: shortcut_actions.h.
  return RunShortcutAction(controller_.get(), command_id);
}

void SidebarView::OnRowDragged(SidebarTabRow* row, const gfx::Point& point) {
  dragging_ = true;
  // With no favorite yet, the grid opens a place to drop on.
  favorites_->SetDragActive(true);
  const DropTarget target = FindDropTarget(row, point);
  ShowDropTarget(target);
  // The tab follows the pointer all the way: over the list (with the
  // insertion line), the favorites, the pastilles, the page and outside.
  drag_ghost_->Show(point, row->DragIcon(), row->DragTitle(),
                    spaces::AccentColor(controller_->active_space().hue),
                    IsDarkTheme(),
                    target.kind == DropTarget::Kind::kNewWindow,
                    /*below=*/target.kind == DropTarget::Kind::kOntoRow ||
                        target.kind == DropTarget::Kind::kSplitOntoRow ||
                        target.kind == DropTarget::Kind::kIntoFolder);
}

void SidebarView::OnRowDropped(SidebarTabRow* row, const gfx::Point& point) {
  DropTarget target = FindDropTarget(row, point);
  HideDropTarget();
  // Posted: the row is still handling its mouse release, and the drop
  // rebuilds the list.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SidebarView::Drop, weak_factory_.GetWeakPtr(),
                                row->spec(), std::move(target), point));
}

void SidebarView::OnRowDragCanceled(SidebarTabRow* row) {
  HideDropTarget();
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&SidebarView::EndDrag, weak_factory_.GetWeakPtr()));
}

void SidebarView::OnFolderDragged(FolderRow* folder, const gfx::Point& point) {
  dragging_ = true;
  ShowDropTarget(FindFolderDropTarget(folder, point));
}

void SidebarView::OnFolderDropped(FolderRow* folder, const gfx::Point& point) {
  const DropTarget target = FindFolderDropTarget(folder, point);
  HideDropTarget();
  // Posted: the row is still handling its mouse release, and the move
  // rebuilds the list.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<SidebarView> self, std::string folder_id,
             DropTarget target) {
            if (!self) {
              return;
            }
            using Kind = DropTarget::Kind;
            const std::string anchor = target.folder_id.empty()
                                           ? target.row.entry_id
                                           : target.folder_id;
            if ((target.kind == Kind::kBefore ||
                 target.kind == Kind::kAfter) &&
                !anchor.empty()) {
              self->controller_->MoveEntryNextTo(folder_id, anchor,
                                                 target.kind == Kind::kAfter);
            } else if (target.kind == Kind::kPinned) {
              // Onto the line under the pinned sites: last.
              const spaces::PinnedTree& pinned =
                  self->controller_->active_space().pinned;
              if (!pinned.empty() && pinned.back().id != folder_id) {
                self->controller_->MoveEntryNextTo(folder_id,
                                                   pinned.back().id,
                                                   /*after=*/true);
              }
            }
            self->EndDrag();
          },
          weak_factory_.GetWeakPtr(), folder->folder_id(), target));
}

void SidebarView::OnFolderDragCanceled(FolderRow* folder) {
  HideDropTarget();
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&SidebarView::EndDrag, weak_factory_.GetWeakPtr()));
}

SidebarView::DropTarget SidebarView::FindFolderDropTarget(
    FolderRow* dragged,
    const gfx::Point& point) {
  using Kind = DropTarget::Kind;
  DropTarget target;
  gfx::Point in_list = point;
  views::View::ConvertPointFromScreen(list_, &in_list);
  gfx::Point in_scroll = point;
  views::View::ConvertPointFromScreen(scroll_, &in_scroll);
  if (!scroll_->GetLocalBounds().Contains(in_scroll)) {
    return target;
  }
  // Never next to its own contents.
  const spaces::PinnedEntry* moved = spaces::FindEntry(
      controller_->active_space().pinned, dragged->folder_id());
  auto inside_moved = [&](const std::string& id) {
    return moved && spaces::FindEntry(moved->children, id);
  };
  const auto& children = list_->children();
  for (size_t i = 0; i < children.size(); ++i) {
    views::View* child = children[i];
    if (!child->bounds().Contains(in_list) || child == dragged) {
      continue;
    }
    if (auto* folder = views::AsViewClass<FolderRow>(child);
        folder && inside_moved(folder->folder_id())) {
      return target;
    }
    if (auto* row = views::AsViewClass<SidebarTabRow>(child);
        row && inside_moved(row->spec().entry_id)) {
      return target;
    }
    const Kind side = in_list.y() < child->bounds().CenterPoint().y()
                          ? Kind::kBefore
                          : Kind::kAfter;
    if (auto* folder = views::AsViewClass<FolderRow>(child)) {
      target.kind = side;
      target.folder_id = folder->folder_id();
    } else if (auto* row = views::AsViewClass<SidebarTabRow>(child);
               row && !row->spec().entry_id.empty() &&
               row->spec().indent == 0) {
      // Next to a pinned site at the top level (not inside a folder).
      target.kind = side;
      target.row = row->spec();
    } else if (i < row_keys_.size() && row_keys_[i].starts_with("d")) {
      target.kind = Kind::kPinned;
    }
    return target;
  }
  return target;
}

SidebarView::DropTarget SidebarView::FindDropTarget(SidebarTabRow* dragged,
                                                    const gfx::Point& point) {
  using Kind = DropTarget::Kind;
  DropTarget target;
  const RowSpec& spec = dragged->spec();
  tabs::TabInterface* tab = spec.tab ? spec.tab->Get() : nullptr;

  // Onto another Space's pastille: into that Space.
  if (space_bar_->GetVisible() &&
      space_bar_->GetBoundsInScreen().Contains(point)) {
    const std::string space = space_bar_->SpaceAt(point);
    if (!space.empty() &&
        controller_->CanMoveToSpace(tab, spec.entry_id, space)) {
      target.kind = Kind::kIntoSpace;
      target.space_id = space;
    }
    return target;
  }

  // Onto the middle of a favorite: the tab joins it (any site, as in the
  // onboarding). Elsewhere in the grid (a tile's sides, a gap): a new
  // favorite there (an open tab, or a pinned site).
  if (favorites_->GetVisible() &&
      favorites_->GetBoundsInScreen().Contains(point)) {
    const std::string id = favorites_->FavoriteAt(point, /*middle=*/true);
    if (!id.empty() && controller_->CanGroupIntoFavorite(id, tab)) {
      target.kind = Kind::kIntoFavorite;
      target.favorite_id = id;
    } else if (!spec.split && (tab ? !controller_->IsFavoriteTab(tab)
                                   : !spec.entry_id.empty())) {
      target.kind = Kind::kNewFavorite;
      target.favorite_index = favorites_->InsertIndexAt(point);
    }
    return target;
  }

  // In the list: between rows, into a folder, or onto "Épinglés".
  gfx::Point in_scroll = point;
  views::View::ConvertPointFromScreen(scroll_, &in_scroll);
  if (scroll_->GetLocalBounds().Contains(in_scroll)) {
    return FindListDropTarget(spec, dragged, point);
  }

  // Over the page (design: each page of a split): a split on its nearest
  // edge, a new window in its middle. The shown tab (or split), or any tab
  // over a full split, can only leave for a new window.
  const gfx::Rect zone = browser_view_->multi_contents_view()->GetBoundsInScreen();
  if (zone.Contains(point)) {
    if (!tab) {
      return target;
    }
    if (!controller_->CanJoinSplit(tab)) {
      target.kind = Kind::kNewWindow;
      return target;
    }
    gfx::Rect page = zone;
    tabs::TabInterface* anchor = controller_->ActiveTab();
    if (browser_view_->multi_contents_view()->IsInSplitView()) {
      // The page under the pointer, or the nearest (in the gap between two).
      int best = std::numeric_limits<int>::max();
      for (ContentsContainerView* container :
           browser_view_->multi_contents_view()->contents_container_views()) {
        content::WebContents* contents =
            container->contents_view()->web_contents();
        if (!container->GetVisible() || !contents) {
          continue;
        }
        const gfx::Rect bounds = container->GetBoundsInScreen();
        const int distance = bounds.ManhattanDistanceToPoint(point);
        if (distance < best) {
          best = distance;
          page = bounds;
          anchor = tabs::TabInterface::MaybeGetFromContents(contents);
        }
      }
    }
    const float x = static_cast<float>(point.x() - page.x()) / page.width();
    const float y = static_cast<float>(point.y() - page.y()) / page.height();
    if (x > 0.3f && x < 0.7f && y > 0.3f && y < 0.7f) {
      target.kind = Kind::kNewWindow;
      return target;
    }
    const float nearest = std::min({x, 1 - x, y, 1 - y});
    target.kind = nearest == x       ? Kind::kSplitLeft
                  : nearest == 1 - x ? Kind::kSplitRight
                  : nearest == y     ? Kind::kSplitTop
                                     : Kind::kSplitBottom;
    if (anchor) {
      target.split_anchor = anchor->GetHandle();
    }
    target.split_page = page;
    return target;
  }

  // Out of the window: into another Bro window under the pointer (where it
  // is dropped in its list, else next to the page it shows), or a new window
  // there.
  if (tab && !GetWidget()->GetWindowBoundsInScreen().Contains(point)) {
    target.kind = Kind::kNewWindow;
    if (BrowserWindowInterface* other = controller_->OtherWindowAt(point);
        other && controller_->CanMoveToWindow(tab)) {
      if (SidebarView* sidebar = ForWindow(other);
          sidebar && sidebar->scroll_->IsDrawn() && !sidebar->IsCompact() &&
          sidebar->scroll_->GetBoundsInScreen().Contains(point)) {
        target = sidebar->FindListDropTarget(spec, /*dragged=*/nullptr, point);
        target.in_other_list = target.kind != Kind::kNone;
      }
      if (!target.in_other_list) {
        target = DropTarget();
        target.kind = Kind::kOtherWindow;
      }
      target.window = other->GetWeakPtr();
    }
  }
  return target;
}

SidebarView::DropTarget SidebarView::FindListDropTarget(
    const RowSpec& spec,
    SidebarTabRow* dragged,
    const gfx::Point& point) {
  using Kind = DropTarget::Kind;
  DropTarget target;
  tabs::TabInterface* tab = spec.tab ? spec.tab->Get() : nullptr;
  gfx::Point in_list = point;
  views::View::ConvertPointFromScreen(list_, &in_list);
  const auto& children = list_->children();
  for (size_t i = 0; i < children.size(); ++i) {
    views::View* child = children[i];
    if (!child->bounds().Contains(in_list)) {
      continue;
    }
    if (auto* row = views::AsViewClass<SidebarTabRow>(child)) {
      if (row == dragged) {
        return target;
      }
      // A split cannot be pinned: it only moves among today's tabs.
      const bool pinned_row = !row->spec().entry_id.empty();
      if (spec.split && pinned_row) {
        return target;
      }
      target.row = row->spec();
      // On its middle half, the two make a folder or a split, as the row then
      // says; above or below, the dragged one goes there.
      const gfx::Rect bounds = child->bounds();
      const int edge = bounds.height() / 4;
      if (dragged && !spec.split && in_list.y() >= bounds.y() + edge &&
          in_list.y() < bounds.bottom() - edge) {
        tabs::TabInterface* row_tab = row->tab();
        target.can_split = tab && row_tab && row_tab != tab;
        target.can_group =
            !row->spec().split &&
            controller_->CanGroupRows(row_tab, row->spec().entry_id, tab,
                                      spec.entry_id);
        if (target.can_split &&
            (!target.can_group || in_list.x() >= bounds.CenterPoint().x())) {
          target.kind = Kind::kSplitOntoRow;
          target.split_anchor = row_tab->GetHandle();
          return target;
        }
        if (target.can_group) {
          target.kind = Kind::kOntoRow;
          return target;
        }
      }
      target.kind = in_list.y() < bounds.CenterPoint().y() ? Kind::kBefore
                                                           : Kind::kAfter;
    } else if (auto* folder = views::AsViewClass<FolderRow>(child)) {
      if (!spec.split) {
        target.kind = Kind::kIntoFolder;
        target.folder_id = folder->folder_id();
      }
    } else if (auto* header = views::AsViewClass<TopicHeader>(child)) {
      // Into the group, unless it is already there.
      if (tab && controller_->TopicOf(tab) != header->topic()) {
        target.kind = Kind::kIntoTopic;
        target.topic = header->topic();
      }
    } else if (i < row_keys_.size() && row_keys_[i].starts_with("d") &&
               !spec.split) {
      target.kind = Kind::kPinned;
    }
    return target;
  }
  return target;
}

void SidebarView::ShowDropTarget(const DropTarget& target) {
  using Kind = DropTarget::Kind;
  const SkColor accent = spaces::AccentColor(controller_->active_space().hue);
  space_bar_->SetDropSpace(target.kind == Kind::kIntoSpace ? target.space_id
                                                           : std::string());

  // In this list, or in another window's.
  SidebarView* other_list =
      target.in_other_list && target.window ? ForWindow(target.window.get())
                                            : nullptr;
  if (other_list_ && other_list_.get() != other_list) {
    other_list_->ShowListDropTarget(DropTarget(), accent);
    other_list_->EndDrag();
  }
  if (other_list && other_list_.get() != other_list) {
    // Its rows stay while it shows where the tab would go.
    other_list->dragging_ = true;
  }
  other_list_ = other_list ? other_list->weak_factory_.GetWeakPtr()
                           : base::WeakPtr<SidebarView>();
  ShowListDropTarget(other_list ? DropTarget() : target, accent);
  if (other_list) {
    other_list->ShowListDropTarget(
        target, spaces::AccentColor(
                    other_list->controller_->active_space().hue));
  }
  favorites_->SetDropHit(target.kind == Kind::kIntoFavorite
                             ? target.favorite_id
                             : std::string());
  favorites_->SetDropInsert(target.kind == Kind::kNewFavorite
                                ? std::make_optional(target.favorite_index)
                                : std::nullopt);

  // Over the page: the half of the page under the pointer that the dragged
  // one would take, or "new window".
  const gfx::Rect zone = browser_view_->multi_contents_view()->GetBoundsInScreen();
  const gfx::Rect page =
      target.split_page.IsEmpty() ? zone : target.split_page;
  gfx::Rect half = page;
  std::u16string label;
  switch (target.kind) {
    case Kind::kSplitLeft:
      half.set_width(page.width() / 2);
      label = Tr(u"Ouvrir en split à gauche");
      break;
    case Kind::kSplitRight:
      half.Subtract(gfx::Rect(page.x(), page.y(), page.width() / 2,
                              page.height()));
      label = Tr(u"Ouvrir en split à droite");
      break;
    case Kind::kSplitTop:
      half.set_height(page.height() / 2);
      label = Tr(u"Ouvrir en split en haut");
      break;
    case Kind::kSplitBottom:
      half.Subtract(gfx::Rect(page.x(), page.y(), page.width(),
                              page.height() / 2));
      label = Tr(u"Ouvrir en split en bas");
      break;
    case Kind::kNewWindow:
      half = gfx::Rect();
      label = Tr(u"Relâcher pour ouvrir dans une nouvelle fenêtre");
      break;
    default:
      label.clear();
  }
  // Over another window: its page tinted with its Space's color.
  BrowserView* other_view =
      target.kind == Kind::kOtherWindow && target.window
          ? BrowserView::GetBrowserViewForBrowser(target.window.get())
          : nullptr;
  SpacesController* other_controller =
      other_view ? SpacesController::FromWindow(target.window.get())
                 : nullptr;
  if (other_view && other_controller) {
    if (other_window_overlay_for_.get() != target.window.get()) {
      other_window_overlay_ = std::make_unique<DropZoneOverlay>(other_view);
      other_window_overlay_for_ = target.window;
    }
    const gfx::Rect other_zone =
        other_view->multi_contents_view()->GetBoundsInScreen();
    other_window_overlay_->Show(
        other_zone, other_zone, Tr(u"Relâcher pour déplacer dans cette fenêtre"),
        spaces::AccentColor(other_controller->active_space().hue),
        IsDarkTheme());
  } else {
    other_window_overlay_.reset();
    other_window_overlay_for_ = nullptr;
  }

  // Only while the pointer is over the page.
  if (!label.empty() && target.kind != Kind::kNewWindow) {
    drop_overlay_->Show(zone, half, label, accent, IsDarkTheme());
  } else if (target.kind == Kind::kNewWindow &&
             zone.Contains(display::Screen::Get()->GetCursorScreenPoint())) {
    drop_overlay_->Show(zone, gfx::Rect(), label, accent, IsDarkTheme());
  } else {
    drop_overlay_->Hide();
  }
}

void SidebarView::ShowListDropTarget(const DropTarget& target,
                                     SkColor accent) {
  using Kind = DropTarget::Kind;
  // Insertion line (design: 2 px, accent, at the row's top or bottom edge).
  bool line = false;
  if (target.kind == Kind::kBefore || target.kind == Kind::kAfter) {
    for (views::View* child : list_->children()) {
      auto* row = views::AsViewClass<SidebarTabRow>(child);
      auto* folder_row = views::AsViewClass<FolderRow>(child);
      const bool anchor =
          target.folder_id.empty()
              ? row && row->spec() == target.row
              : folder_row && folder_row->folder_id() == target.folder_id;
      if (!anchor) {
        continue;
      }
      const gfx::Rect bounds = views::View::ConvertRectToTarget(
          child, this, child->GetLocalBounds());
      const int y = target.kind == Kind::kBefore ? bounds.y() - 2
                                                 : bounds.bottom();
      drop_line_->SetBounds(bounds.x() + 6, y, bounds.width() - 12, 2);
      drop_line_->SetBackground(views::CreateRoundedRectBackground(accent, 1));
      line = true;
      break;
    }
  }
  drop_line_->SetVisible(line);

  FolderRow* folder = nullptr;
  if (target.kind == Kind::kIntoFolder) {
    for (views::View* child : list_->children()) {
      if (auto* f = views::AsViewClass<FolderRow>(child);
          f && f->folder_id() == target.folder_id) {
        folder = f;
      }
    }
  }
  TopicHeader* topic = nullptr;
  if (target.kind == Kind::kIntoTopic) {
    for (views::View* child : list_->children()) {
      if (auto* header = views::AsViewClass<TopicHeader>(child);
          header && header->topic() == target.topic) {
        topic = header;
      }
    }
  }
  if (drop_topic_ && drop_topic_ != topic) {
    drop_topic_->SetDropHighlight(std::nullopt);
  }
  drop_topic_ = topic;
  if (drop_topic_) {
    drop_topic_->SetDropHighlight(accent);
  }
  SidebarTabRow* onto = nullptr;
  const bool split = target.kind == Kind::kSplitOntoRow;
  if (target.kind == Kind::kOntoRow || split) {
    for (views::View* child : list_->children()) {
      if (auto* row = views::AsViewClass<SidebarTabRow>(child);
          row && row->spec() == target.row) {
        onto = row;
      }
    }
  }
  if (drop_row_ && drop_row_ != onto) {
    drop_row_->SetDropChoice(std::nullopt);
  }
  drop_row_ = onto;
  if (drop_row_) {
    drop_row_->SetDropChoice(
        SidebarTabRow::DropChoice{.accent = accent,
                                  .folder = target.can_group,
                                  .split = target.can_split,
                                  .split_chosen = split});
  }
  if (drop_folder_ && drop_folder_ != folder) {
    drop_folder_->SetDropHighlight(std::nullopt);
  }
  drop_folder_ = folder;
  if (drop_folder_) {
    drop_folder_->SetDropHighlight(accent);
  }
}

void SidebarView::HideDropTarget() {
  drop_line_->SetVisible(false);
  space_bar_->SetDropSpace(std::string());
  favorites_->SetDropHit(std::string());
  favorites_->SetDropInsert(std::nullopt);
  if (drop_folder_) {
    drop_folder_->SetDropHighlight(std::nullopt);
    drop_folder_ = nullptr;
  }
  if (drop_row_) {
    drop_row_->SetDropChoice(std::nullopt);
    drop_row_ = nullptr;
  }
  if (drop_topic_) {
    drop_topic_->SetDropHighlight(std::nullopt);
    drop_topic_ = nullptr;
  }
  drop_overlay_->Hide();
  other_window_overlay_.reset();
  other_window_overlay_for_ = nullptr;
  if (other_list_) {
    other_list_->ShowListDropTarget(DropTarget(), SK_ColorTRANSPARENT);
    other_list_->EndDrag();
    other_list_ = nullptr;
  }
  drag_ghost_->Hide();
}

void SidebarView::Drop(RowSpec dragged, DropTarget target, gfx::Point point) {
  using Kind = DropTarget::Kind;
  tabs::TabInterface* tab = dragged.tab ? dragged.tab->Get() : nullptr;
  const spaces::PinnedTree& pinned = controller_->active_space().pinned;
  const bool dragged_pinned =
      !dragged.entry_id.empty() && spaces::FindEntry(pinned, dragged.entry_id);

  if (target.in_other_list) {
    // Into that window, then where it was dropped in its list.
    if (tab && target.window) {
      base::WeakPtr<SidebarView> other;
      if (SidebarView* sidebar = ForWindow(target.window.get())) {
        other = sidebar->weak_factory_.GetWeakPtr();
      }
      controller_->MoveToWindow(tab, target.window.get());
      if (other) {
        other->DropFromOtherWindow(tab, std::move(target));
      }
    }
    EndDrag();
    return;
  }

  switch (target.kind) {
    case Kind::kNone:
      break;
    case Kind::kBefore:
    case Kind::kAfter: {
      const bool after = target.kind == Kind::kAfter;
      const RowSpec& anchor = target.row;
      if (!anchor.entry_id.empty() &&
          spaces::FindEntry(pinned, anchor.entry_id)) {
        // Among the pinned sites.
        if (dragged_pinned) {
          controller_->MoveEntryNextTo(dragged.entry_id, anchor.entry_id,
                                       after);
        } else if (tab) {
          controller_->PinTabNextTo(tab, anchor.entry_id, after);
        }
        break;
      }
      // Among today's tabs: a pinned site dropped there is unpinned.
      if (dragged_pinned) {
        controller_->Unpin(dragged.entry_id);
      }
      tabs::TabInterface* anchor_tab = anchor.tab ? anchor.tab->Get() : nullptr;
      if (tab && anchor_tab) {
        controller_->MoveTabNextTo(tab, anchor_tab, after);
        // In the group of the tab it was dropped next to ("Ranger").
        controller_->SetTopic(tab, controller_->TopicOf(anchor_tab));
      }
      break;
    }
    case Kind::kIntoTopic:
      // A pinned site dropped there is unpinned, as among today's tabs.
      if (dragged_pinned) {
        controller_->Unpin(dragged.entry_id);
      }
      if (tab) {
        controller_->MoveToTopic(tab, target.topic);
      }
      break;
    case Kind::kIntoFavorite:
      if (tab) {
        tips_->Done(TipId::kFavoriteGroup);
        controller_->GroupIntoFavorite(target.favorite_id, tab);
      }
      break;
    case Kind::kIntoSpace:
      controller_->MoveToSpace(tab, dragged_pinned ? dragged.entry_id
                                                   : std::string(),
                               target.space_id);
      break;
    case Kind::kOntoRow:
      controller_->GroupRows(target.row.tab ? target.row.tab->Get() : nullptr,
                             target.row.entry_id, tab, dragged.entry_id);
      break;
    case Kind::kSplitOntoRow:
      // The row's page shown, the dragged one joins it on its right.
      if (tabs::TabInterface* anchor =
              target.split_anchor ? target.split_anchor->Get() : nullptr;
          tab && anchor && anchor != tab) {
        controller_->ActivateTab(anchor);
        controller_->JoinSplit(tab, anchor, SplitSide::kRight);
      }
      break;
    case Kind::kNewFavorite:
      if (tab) {
        controller_->AddFavorite(tab, target.favorite_index);
      } else if (dragged_pinned) {
        controller_->AddFavoriteFromEntry(dragged.entry_id,
                                          target.favorite_index);
      }
      break;
    case Kind::kIntoFolder:
      if (dragged_pinned) {
        controller_->MoveEntry(dragged.entry_id, target.folder_id);
      } else if (tab) {
        controller_->PinTab(tab, target.folder_id);
      }
      break;
    case Kind::kPinned:
      if (dragged_pinned) {
        controller_->MoveEntry(dragged.entry_id, "");
      } else if (tab) {
        controller_->PinTab(tab, "");
      }
      break;
    case Kind::kSplitLeft:
    case Kind::kSplitRight:
    case Kind::kSplitTop:
    case Kind::kSplitBottom:
      if (tab) {
        // The dragged page joins the shown one (or split), on the side of
        // the page it was dropped on.
        controller_->JoinSplit(
            tab, target.split_anchor ? target.split_anchor->Get() : nullptr,
            target.kind == Kind::kSplitLeft    ? SplitSide::kLeft
            : target.kind == Kind::kSplitRight ? SplitSide::kRight
            : target.kind == Kind::kSplitTop   ? SplitSide::kTop
                                               : SplitSide::kBottom);
      }
      break;
    case Kind::kNewWindow:
      if (tab) {
        controller_->MoveToNewWindowAt(tab, point);
      }
      break;
    case Kind::kOtherWindow:
      if (tab && target.window) {
        controller_->MoveToWindow(tab, target.window.get());
      }
      break;
  }
  EndDrag();
}

void SidebarView::DropFromOtherWindow(tabs::TabInterface* tab,
                                      DropTarget target) {
  if (browser_view_->browser()->GetTabStripModel()->GetIndexOfTab(tab) ==
      TabStripModel::kNoTab) {
    return;
  }
  // As a row of this window: a pinned site of the Space it shows stays one
  // (MoveToWindow keeps it pinned then).
  RowSpec spec{
      .tab = tab->GetHandle(),
      .entry_id = spaces::GetTabValue(tab->GetHandle(), spaces::kPinnedKey)
                      .value_or(""),
      .split = tab->IsSplit()};
  target.in_other_list = false;
  target.window = nullptr;
  Drop(std::move(spec), std::move(target), gfx::Point());
}

void SidebarView::RunDragTest(std::string test) {
  std::vector<std::string> parts = base::SplitString(
      test, ":", base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
  std::vector<SidebarTabRow*> rows;
  for (views::View* child : list_->children()) {
    if (auto* row = views::AsViewClass<SidebarTabRow>(child)) {
      rows.push_back(row);
    }
  }
  size_t from = 0;
  if (parts.size() < 2 || !base::StringToSizeT(parts[0], &from) ||
      from >= rows.size()) {
    return;
  }
  gfx::Point point;
  const gfx::Rect zone = browser_view_->multi_contents_view()->GetBoundsInScreen();
  size_t to = 0;
  if (parts[1] == "row" && parts.size() == 4 &&
      base::StringToSizeT(parts[2], &to) && to < rows.size()) {
    const gfx::Rect bounds = rows[to]->GetBoundsInScreen();
    point = gfx::Point(bounds.CenterPoint().x(),
                       parts[3] == "onto"     ? bounds.CenterPoint().y()
                       : parts[3] == "before" ? bounds.y() + 4
                                              : bounds.bottom() - 4);
  } else if (parts[1] == "at" && parts.size() == 4) {
    int x = 0;
    int y = 0;
    if (!base::StringToInt(parts[2], &x) || !base::StringToInt(parts[3], &y)) {
      return;
    }
    point = gfx::Point(x, y);
  } else if (parts[1] == "fav" && parts.size() == 3 &&
             base::StringToSizeT(parts[2], &to) &&
             to < favorites_->children().size()) {
    point = favorites_->children()[to]->GetBoundsInScreen().CenterPoint();
  } else if (parts[1] == "topic" && parts.size() == 3 &&
             base::StringToSizeT(parts[2], &to)) {
    // The N-th group's title.
    for (views::View* child : list_->children()) {
      if (views::IsViewClass<TopicHeader>(child) && to-- == 0) {
        point = child->GetBoundsInScreen().CenterPoint();
        break;
      }
    }
  } else if (parts[1] == "favzone") {
    // The favorites' place (it opens while dragging when there is none).
    point = favorites_->GetBoundsInScreen().origin() +
            gfx::Vector2d(favorites_->width() / 2, 22);
  } else if (parts[1] == "pinned") {
    for (size_t i = 0; i < row_keys_.size(); ++i) {
      if (row_keys_[i].starts_with("d")) {
        point = list_->children()[i]->GetBoundsInScreen().CenterPoint();
      }
    }
  } else if ((parts[1] == "zone" && parts.size() == 3) ||
             (parts[1] == "page" && parts.size() == 4)) {
    // "page:I:side": near that side of page I of the shown split.
    gfx::Rect area = zone;
    size_t page = 0;
    if (parts[1] == "page") {
      if (!base::StringToSizeT(parts[2], &page)) {
        return;
      }
      for (ContentsContainerView* container :
           browser_view_->multi_contents_view()->contents_container_views()) {
        if (container->GetVisible() && page-- == 0) {
          area = container->GetBoundsInScreen();
          break;
        }
      }
      parts[2] = parts[3];
    }
    const std::map<std::string, gfx::Point> sides = {
        {"left", gfx::Point(area.x() + area.width() / 10, area.CenterPoint().y())},
        {"right", gfx::Point(area.right() - area.width() / 10,
                             area.CenterPoint().y())},
        {"top", gfx::Point(area.CenterPoint().x(), area.y() + area.height() / 10)},
        {"bottom", gfx::Point(area.CenterPoint().x(),
                              area.bottom() - area.height() / 10)},
        {"center", area.CenterPoint()},
    };
    if (auto it = sides.find(parts[2]); it != sides.end()) {
      point = it->second;
    }
  } else {
    return;
  }
  OnRowDragged(rows[from], point);
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<SidebarView> self, RowSpec spec, gfx::Point point) {
            if (!self) {
              return;
            }
            for (views::View* child : self->list_->children()) {
              if (auto* row = views::AsViewClass<SidebarTabRow>(child);
                  row && row->spec() == spec) {
                self->OnRowDropped(row, point);
                return;
              }
            }
          },
          weak_factory_.GetWeakPtr(), rows[from]->spec(), point),
      base::Seconds(3));
}

void SidebarView::EndDrag() {
  dragging_ = false;
  favorites_->SetDragActive(false);
  if (refresh_pending_) {
    refresh_pending_ = false;
  }
  Refresh();
}

void SidebarView::ToggleSidebar() {
  if (state_controller_->IsCollapsed()) {
    state_controller_->RequestCollapse(false);
    return;
  }
  hide_->Toggle();
}

bool SidebarView::IsCompact() const {
  return state_controller_->IsCollapsed() || (width() > 0 && width() < 150);
}

bool SidebarView::IsDarkTheme() const {
  return color_utils::IsDark(
      GetColorProvider()->GetColor(ui::kColorWindowBackground));
}

BEGIN_METADATA(SidebarView)
END_METADATA

}  // namespace bro
