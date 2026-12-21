#ifndef BRO_BROWSER_UI_SIDEBAR_ROWS_H_
#define BRO_BROWSER_UI_SIDEBAR_ROWS_H_

#include <memory>
#include <optional>
#include <string>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "bro/browser/ui/bro_menu.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/view.h"

namespace views {
class ImageView;
class Label;
class LabelButton;
class Textfield;
}  // namespace views

// The non-tab rows of Bro's sidebar list (design system sizes and colors).
namespace bro {


class SpacesController;

// Whether the sidebar is drawn on a dark material.
bool IsDarkTheme(const views::View* view);

// A site's icon under the pointer (a favorite's, a tab's): it grows by
// `scale` and tilts by `degrees`, a little past them first, and settles
// back when the pointer leaves. On its own layer while it moves; still when
// the system asks for less motion.
void AnimateIconHover(views::View* icon,
                      bool hovered,
                      float scale,
                      float degrees);

// "Épinglés   +" / "Aujourd'hui   Nettoyer": an 11 px semibold tertiary
// label with an optional action on the right and an optional context menu.
class SectionHeader : public views::View, public views::ContextMenuController {
  METADATA_HEADER(SectionHeader, views::View)

 public:
  static constexpr int kHeight = 26;

  // `action_label` empty: a "+" icon button. `menu` (a BroMenu tinted with
  // the active Space's accent) may be null. A null `action`: the button
  // opens `menu` below it ("Sur l'iPhone · 3 onglets").
  SectionHeader(std::u16string title,
                std::u16string action_label,
                std::u16string action_tooltip,
                base::RepeatingClosure action,
                BroMenu::PageFactory menu,
                const SpacesController* controller);
  ~SectionHeader() override;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;
  void OnThemeChanged() override;

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

 private:
  void ShowMenuBelowAction();

  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Button> action_ = nullptr;
  BroMenu::PageFactory menu_;
  const raw_ptr<const SpacesController> controller_;
};

class InlineRenameField;

// A group's title among today's tabs ("Ranger"): small tertiary capitals
// over its tabs, no card. Under the pointer, a pencil renames it and ×
// removes it (its tabs stay, before the groups); a right click opens the
// same, and closing its tabs. A tab dropped on it joins the group.
class TopicHeader : public views::View, public views::ContextMenuController {
  METADATA_HEADER(TopicHeader, views::View)

 public:
  TopicHeader(SpacesController* controller, std::string topic);
  ~TopicHeader() override;

  const std::string& topic() const { return topic_; }
  // Its name, ready to type.
  void StartRename();
  // A dragged tab would join this group: tinted with `accent`.
  void SetDropHighlight(std::optional<SkColor> accent);

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;
  void OnThemeChanged() override;
  void OnPaintBackground(gfx::Canvas* canvas) override;
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

 private:
  static BroMenu::Page MenuPage(base::WeakPtr<TopicHeader> header);
  void UpdateHover(bool hovered);
  void EndRename(std::optional<std::u16string> text);
  // Posted: these rebuild the list, this header included.
  void Remove();

  const raw_ptr<SpacesController> controller_;
  const std::string topic_;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::View> rename_ = nullptr;
  raw_ptr<views::View> remove_ = nullptr;
  raw_ptr<InlineRenameField> rename_field_ = nullptr;
  std::optional<SkColor> drop_highlight_;
  base::WeakPtrFactory<TopicHeader> weak_factory_{this};
};

// A hairline between the pinned sites and today's tabs (as Arc's, with no
// section titles). With `clean`: under the pointer, "Ranger" and "Nettoyer"
// show at its right end (the line stops before them); "Nettoyer" closes
// today's tabs; a right click opens `menu` (new folder, archive delay...).
class SidebarDivider : public views::View,
                       public views::ContextMenuController {
  METADATA_HEADER(SidebarDivider, views::View)

 public:
  // "Ranger" (Arc's Tidy): groups today's tabs by subject, then runs the
  // callback it is given (false: nothing done).
  using TidyCallback =
      base::RepeatingCallback<void(base::OnceCallback<void(bool)>)>;

  SidebarDivider();
  SidebarDivider(base::RepeatingClosure clean,
                 TidyCallback tidy,
                 BroMenu::PageFactory menu,
                 const SpacesController* controller);
  ~SidebarDivider() override;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;
  void OnPaint(gfx::Canvas* canvas) override;
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

 private:
  void UpdateHover(bool hovered);
  // While Apple Intelligence sorts: "Rangement…" instead of the buttons,
  // fading in and out.
  void StartTidy();
  void EndTidy();

  raw_ptr<views::Button> clean_ = nullptr;
  raw_ptr<views::Button> tidy_ = nullptr;
  TidyCallback tidy_callback_;
  bool tidying_ = false;
  base::TimeTicks tidy_start_;
  base::RepeatingTimer frame_timer_;
  BroMenu::PageFactory menu_;
  const raw_ptr<const SpacesController> controller_ = nullptr;
  base::WeakPtrFactory<SidebarDivider> weak_factory_{this};
};

// "+ Nouvel onglet   ⌘T", first row of today's tabs.
class NewTabRow : public views::Button {
  METADATA_HEADER(NewTabRow, views::Button)

 public:
  explicit NewTabRow(PressedCallback callback);
  ~NewTabRow() override;

  void SetCompact(bool compact);

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;
  void OnThemeChanged() override;
  void PaintButtonContents(gfx::Canvas* canvas) override;

 private:
  raw_ptr<views::Label> label_ = nullptr;
  raw_ptr<views::Label> shortcut_ = nullptr;
  // ⌘T, or the user's own.
  base::CallbackListSubscription shortcut_changed_;
  bool compact_ = false;
};

// The archive's group for a tab: today, yesterday, a day of the last week
// ("Lundi"), then earlier.
std::u16string DaySection(base::Time time);

// Beside a tab: how long ago today, the time on the days of the week (their
// group gives the day), how many days ago before.
std::u16string ArchivedWhen(base::Time time);

// The mockup's rename field: 22 px high, radius 5, field background and a
// 2 px ring of the accent at 45 %. Enter or focus loss commits, Esc cancels.
// Its keys stay its own: Space must not press the row it sits in.
class InlineRenameField : public views::Textfield,
                          public views::TextfieldController {
  METADATA_HEADER(InlineRenameField, views::Textfield)

 public:
  // Called once, just after the key or blur: the new text, or nullopt when
  // canceled. The owner removes the field then.
  using EndCallback =
      base::OnceCallback<void(std::optional<std::u16string> text)>;

  InlineRenameField(const std::u16string& text,
                    const std::u16string& accessible_name,
                    SkColor accent,
                    bool semibold,
                    EndCallback on_end);
  ~InlineRenameField() override;

  // Focuses it with its text selected.
  void Begin();
  // Ends as soon as it has text (an emoji picked from the system's panel).
  void set_end_on_text(bool end_on_text) { end_on_text_ = end_on_text; }

  // views::Textfield:
  void OnBlur() override;
  void OnPaintBackground(gfx::Canvas* canvas) override;
  void OnKeyEvent(ui::KeyEvent* event) override;

  // views::TextfieldController:
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& key_event) override;
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override;

 private:
  void End(bool commit);

  const SkColor accent_;
  bool end_on_text_ = false;
  EndCallback on_end_;
  base::WeakPtrFactory<InlineRenameField> weak_factory_{this};
};

// A folder of pinned sites: chevron, folder icon, name, and its number of
// sites when collapsed. Click toggles; right click renames or deletes.
class FolderRow : public views::Button, public views::ContextMenuController {
  METADATA_HEADER(FolderRow, views::Button)

 public:
  // Dragging a folder moves it among the pinned sites (screen coordinates).
  class DragDelegate {
   public:
    virtual void OnFolderDragged(FolderRow* folder,
                                 const gfx::Point& point) = 0;
    // Called last: the delegate may delete the row afterwards.
    virtual void OnFolderDropped(FolderRow* folder,
                                 const gfx::Point& point) = 0;
    virtual void OnFolderDragCanceled(FolderRow* folder) = 0;

   protected:
    virtual ~DragDelegate() = default;
  };

  // `indent`: nesting level (0: at the root of the pinned sites).
  FolderRow(SpacesController* controller, std::string folder_id, int indent);
  ~FolderRow() override;

  void set_drag_delegate(DragDelegate* delegate) { drag_delegate_ = delegate; }
  bool OnMousePressed(const ui::MouseEvent& event) override;
  bool OnMouseDragged(const ui::MouseEvent& event) override;
  void OnMouseReleased(const ui::MouseEvent& event) override;
  void OnMouseCaptureLost() override;

  const std::string& folder_id() const { return folder_id_; }
  int indent() const { return indent_; }
  // On a folder card (the root folders'): its background 4 px further in.
  void SetInCard(bool in_card);
  void Update(bool compact);
  // A dragged row would go into this folder: tinted with `accent`.
  void SetDropHighlight(std::optional<SkColor> accent);
  // Its name, ready to type (a folder just made).
  void StartRename();

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;
  void OnPaintBackground(gfx::Canvas* canvas) override;
  void PaintButtonContents(gfx::Canvas* canvas) override;

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

 private:
  // The mockup's folder menu: rename, color, delete.
  static BroMenu::Page MenuPage(base::WeakPtr<FolderRow> row);
  static BroMenu::Page ColorPage(base::WeakPtr<FolderRow> row);
  gfx::Rect IconBounds() const;
  void EndRename(std::optional<std::u16string> text);

  const raw_ptr<SpacesController> controller_;
  const std::string folder_id_;
  const int indent_;
  bool in_card_ = false;
  std::optional<SkColor> drop_highlight_;
  bool expanded_ = true;
  // Closed, with a site inside that has news (TabState::news).
  bool news_ = false;
  SkColor folder_color_ = SK_ColorGRAY;
  raw_ptr<DragDelegate> drag_delegate_ = nullptr;
  gfx::Point press_point_;
  bool dragging_ = false;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> count_ = nullptr;
  raw_ptr<InlineRenameField> rename_field_ = nullptr;
  bool compact_ = false;
  base::WeakPtrFactory<FolderRow> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_SIDEBAR_ROWS_H_
