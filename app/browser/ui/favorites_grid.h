#ifndef BRO_BROWSER_UI_FAVORITES_GRID_H_
#define BRO_BROWSER_UI_FAVORITES_GRID_H_

#include <optional>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "bro/browser/spaces/favorites.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/views/animation/bounds_animator.h"
#include "ui/views/view.h"

namespace bro {

class SpacesController;
class FavoriteTile;

// The favorites grid at the top of the sidebar, the same in every Space
// (design system: 10 px tiles radius, 4 columns). The first favorite is a
// large tile (2 × 2 cells) with its name; the others are small tiles. A red
// badge shows the unread count a site puts in its title; a dot marks the
// favorites that are open. Collapsed sidebar: one icon per row.
class FavoritesGrid : public views::View {
  METADATA_HEADER(FavoritesGrid, views::View)

 public:
  explicit FavoritesGrid(SpacesController* controller);
  FavoritesGrid(const FavoritesGrid&) = delete;
  FavoritesGrid& operator=(const FavoritesGrid&) = delete;
  ~FavoritesGrid() override;

  void Update(bool compact);

  // The favorite whose tile is at `screen_point`, if any (`middle`: only its
  // middle half across, its sides being between tiles).
  std::string FavoriteAt(const gfx::Point& screen_point,
                         bool middle = false) const;
  // The tile of the favorite `id` (null: not shown).
  views::View* TileFor(const std::string& id) const;
  // Highlights favorite `id`'s tile as a drop target ("" for none).
  void SetDropHit(const std::string& id);

  // A tab is dragged in the sidebar: with no favorite, a place to drop it
  // shows ("Déposer ici pour ajouter aux favoris").
  void SetDragActive(bool active);
  // Where a tab dropped at `screen_point` would become a favorite (before
  // the tile under it, or after it on its right half).
  size_t InsertIndexAt(const gfx::Point& screen_point) const;
  // Shows that place (an accent bar between tiles), or nothing.
  void SetDropInsert(std::optional<size_t> index);
  // A tile dragged among the others (`point` in the grid): lifted, it
  // follows the pointer; the others slide to make room where it would go;
  // dropped, the favorite takes that place (canceled, it goes back).
  void BeginTileDrag(views::View* tile, const gfx::Point& point);
  void TileDragged(const gfx::Point& point);
  void EndTileDrag(bool commit);

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;
  void PaintChildren(const views::PaintInfo& info) override;
  void OnPaint(gfx::Canvas* canvas) override;

 private:
  // Bounds of tiles of `sizes`, in this order, in `width`.
  std::vector<gfx::Rect> TileBounds(
      int width,
      const std::vector<spaces::TileSize>& sizes) const;
  // The tiles in the order shown (while one is dragged, where it would go).
  std::vector<views::View*> ShownOrder() const;
  static std::vector<spaces::TileSize> SizesOf(
      const std::vector<views::View*>& tiles);
  // Follows the pointer: the lifted tile's transform from its place.
  void UpdateDraggedTransform();

  const raw_ptr<SpacesController> controller_;
  std::vector<std::string> tile_ids_;
  bool compact_ = false;
  bool drag_active_ = false;
  std::optional<size_t> drop_insert_;
  // The tile being dragged among the others, the order shown meanwhile, the
  // pointer and where it holds the tile.
  raw_ptr<views::View> dragged_ = nullptr;
  std::vector<raw_ptr<views::View, VectorExperimental>> drag_order_;
  gfx::Point drag_point_;
  gfx::Vector2d grab_offset_;
  views::BoundsAnimator bounds_animator_{this, /*use_transforms=*/false};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_FAVORITES_GRID_H_
