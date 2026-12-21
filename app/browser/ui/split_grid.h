#ifndef BRO_BROWSER_UI_SPLIT_GRID_H_
#define BRO_BROWSER_UI_SPLIT_GRID_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/controls/resize_area.h"
#include "ui/views/controls/resize_area_delegate.h"

// A split of up to 4 pages (design: BroWindow, the split grid): columns,
// left to right, of pages, top to bottom. Pages are numbered in the split's
// tab order, column after column. Chromium only lays out 2 pages: its
// contents view uses this for 3 and 4 (patch).
namespace bro {

using SplitGrid = split_tabs::SplitTabVisualData::BroGrid;

inline constexpr size_t kMaxSplitPages = 4;

enum class SplitSide { kLeft, kRight, kTop, kBottom };

// The grid of a split of `pages` pages: from Chromium's layout and ratio for
// 2, from Bro's grid for 3 or 4 (a default one when it is missing or stale,
// e.g. after a restart: 3 columns for 3 pages, 2 × 2 for 4).
SplitGrid GridOf(const split_tabs::SplitTabVisualData& visual_data,
                 size_t pages);

// Stores `grid` in `visual_data`: as Chromium's layout and ratio for 2 pages
// (Bro's grid then empty), as Bro's grid for 3 or 4.
void StoreGrid(const SplitGrid& grid,
               split_tabs::SplitTabVisualData& visual_data);

size_t PageCount(const SplitGrid& grid);

// Adds a page on `side` of page `anchor`, which gives it half its room;
// returns the new page's number (the pages after it shift by one).
size_t InsertPage(SplitGrid& grid, size_t anchor, SplitSide side);

// Removes page `page`: its neighbor in the column (or, if alone, the
// neighboring column) takes its room.
void RemovePage(SplitGrid& grid, size_t page);

// `grid` as text, kept with the split's tabs across restarts (Chromium's
// session keeps only its 2-page layout): "2,2;0.5,0.5;0.5,0.5,0.5,0.5".
std::string SerializeGrid(const SplitGrid& grid);
// Null when `text` is not a valid grid.
std::optional<SplitGrid> ParseGrid(std::string_view text);

// Bounds of each page in `area`, `gap` apart.
std::vector<gfx::Rect> PageBounds(const SplitGrid& grid,
                                  const gfx::Rect& area,
                                  int gap);

// The gaps between pages, where they are resized: between columns `index`
// and `index + 1` (`between_columns`), or between pages `index` and
// `index + 1` of a column.
struct SplitDivider {
  bool between_columns = true;
  size_t index = 0;
  gfx::Rect bounds;
};
std::vector<SplitDivider> Dividers(const SplitGrid& grid,
                                   const gfx::Rect& area,
                                   int gap);

// Moves `divider` by `amount` pixels from where it was in `start` (the grid
// when the drag began). No page gets under a tenth of the room.
SplitGrid MoveDivider(const SplitGrid& start,
                      const SplitDivider& divider,
                      int amount,
                      const gfx::Rect& area,
                      int gap);

// A gap between two pages of a grid, dragged to resize them. Reports the
// drag (pixels since it began) to `on_resize`.
class SplitDividerView : public views::ResizeArea,
                         public views::ResizeAreaDelegate {
  METADATA_HEADER(SplitDividerView, views::ResizeArea)

 public:
  using ResizeCallback =
      base::RepeatingCallback<void(const SplitDivider& divider,
                                   int amount,
                                   bool done)>;
  explicit SplitDividerView(ResizeCallback on_resize);
  SplitDividerView(const SplitDividerView&) = delete;
  SplitDividerView& operator=(const SplitDividerView&) = delete;
  ~SplitDividerView() override;

  void SetDivider(const SplitDivider& divider);
  const SplitDivider& divider() const { return divider_; }

  // views::ResizeAreaDelegate:
  void OnResize(int resize_amount, bool done_resizing) override;

 private:
  ResizeCallback on_resize_;
  SplitDivider divider_;
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_SPLIT_GRID_H_
