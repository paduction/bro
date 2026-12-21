#include "bro/browser/ui/split_grid.h"

#include <ostream>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace split_tabs {
// Readable failures.
void PrintTo(const SplitTabVisualData::BroGrid& grid, std::ostream* os) {
  *os << "columns {";
  for (int c : grid.columns) {
    *os << c << " ";
  }
  *os << "} widths {";
  for (double w : grid.widths) {
    *os << w << " ";
  }
  *os << "} heights {";
  for (double h : grid.heights) {
    *os << h << " ";
  }
  *os << "}";
}
}  // namespace split_tabs

namespace bro {
namespace {

using split_tabs::SplitTabLayout;
using split_tabs::SplitTabVisualData;

SplitGrid Grid(std::vector<int> columns,
               std::vector<double> widths,
               std::vector<double> heights) {
  SplitGrid grid;
  grid.columns = std::move(columns);
  grid.widths = std::move(widths);
  grid.heights = std::move(heights);
  return grid;
}

TEST(SplitGridTest, TwoPagesComeFromChromiumsLayout) {
  const SplitGrid side = GridOf(
      SplitTabVisualData(SplitTabLayout::kSideBySide, 0.3), /*pages=*/2);
  EXPECT_EQ(side.columns, (std::vector<int>{1, 1}));
  EXPECT_DOUBLE_EQ(side.widths[0], 0.3);
  EXPECT_DOUBLE_EQ(side.widths[1], 0.7);

  const SplitGrid stacked =
      GridOf(SplitTabVisualData(SplitTabLayout::kStacked, 0.6), 2);
  EXPECT_EQ(stacked.columns, (std::vector<int>{2}));
  EXPECT_DOUBLE_EQ(stacked.heights[0], 0.6);
}

TEST(SplitGridTest, DefaultsWhenMissingOrStale) {
  // 3 pages: 3 columns; 4: 2 × 2 (design). A grid for another page count
  // (stale, e.g. restored) is ignored.
  EXPECT_EQ(GridOf(SplitTabVisualData(), 3).columns,
            (std::vector<int>{1, 1, 1}));
  EXPECT_EQ(GridOf(SplitTabVisualData(), 4).columns,
            (std::vector<int>{2, 2}));
  SplitTabVisualData stale;
  stale.set_bro_grid(Grid({1, 1, 1}, {0.2, 0.3, 0.5}, {1, 1, 1}));
  EXPECT_EQ(GridOf(stale, 4).columns, (std::vector<int>{2, 2}));
  EXPECT_EQ(GridOf(stale, 3).widths, (std::vector<double>{0.2, 0.3, 0.5}));
}

TEST(SplitGridTest, InsertTakesHalfTheAnchor) {
  // Two pages side by side; a third under the first.
  SplitGrid grid = Grid({1, 1}, {0.5, 0.5}, {1, 1});
  EXPECT_EQ(InsertPage(grid, 0, SplitSide::kBottom), 1u);
  EXPECT_EQ(grid.columns, (std::vector<int>{2, 1}));
  EXPECT_EQ(grid.heights, (std::vector<double>{0.5, 0.5, 1}));
  EXPECT_EQ(PageCount(grid), 3u);

  // A fourth on the left of the last page: a new column, half of its own.
  EXPECT_EQ(InsertPage(grid, 2, SplitSide::kLeft), 2u);
  EXPECT_EQ(grid.columns, (std::vector<int>{2, 1, 1}));
  EXPECT_EQ(grid.widths, (std::vector<double>{0.5, 0.25, 0.25}));
  EXPECT_EQ(grid.heights.size(), 4u);
}

TEST(SplitGridTest, InsertOnTopAndRight) {
  SplitGrid grid = Grid({1}, {1}, {1});
  EXPECT_EQ(InsertPage(grid, 0, SplitSide::kTop), 0u);
  EXPECT_EQ(grid.columns, (std::vector<int>{2}));
  EXPECT_EQ(InsertPage(grid, 1, SplitSide::kRight), 2u);
  EXPECT_EQ(grid.columns, (std::vector<int>{2, 1}));
  EXPECT_EQ(grid.widths, (std::vector<double>{0.5, 0.5}));
}

TEST(SplitGridTest, RemoveGivesTheRoomToTheNeighbor) {
  SplitGrid grid = Grid({2, 2}, {0.4, 0.6}, {0.3, 0.7, 0.5, 0.5});
  // The first page of a column: the one under it grows.
  RemovePage(grid, 0);
  EXPECT_EQ(grid.columns, (std::vector<int>{1, 2}));
  EXPECT_EQ(grid.heights, (std::vector<double>{1.0, 0.5, 0.5}));
  // The last page of a column: the one above it grows.
  RemovePage(grid, 2);
  EXPECT_EQ(grid.columns, (std::vector<int>{1, 1}));
  EXPECT_EQ(grid.heights, (std::vector<double>{1.0, 1.0}));
  // A whole column: the one on its left grows.
  RemovePage(grid, 1);
  EXPECT_EQ(grid.columns, (std::vector<int>{1}));
  EXPECT_EQ(grid.widths, (std::vector<double>{1.0}));
}

TEST(SplitGridTest, InsertThenRemoveRestores) {
  const SplitGrid start = Grid({2, 1}, {0.5, 0.5}, {0.5, 0.5, 1});
  for (size_t anchor = 0; anchor < 3; ++anchor) {
    for (SplitSide side : {SplitSide::kLeft, SplitSide::kRight,
                           SplitSide::kTop, SplitSide::kBottom}) {
      // A page removed gives its room to the one before it (above, or the
      // column on the left: design), not to the one it was cut from when
      // that one comes after: tested below.
      if ((side == SplitSide::kLeft && anchor == 2) ||
          (side == SplitSide::kTop && anchor == 1)) {
        continue;
      }
      SplitGrid grid = start;
      const size_t page = InsertPage(grid, anchor, side);
      EXPECT_EQ(PageCount(grid), 4u);
      RemovePage(grid, page);
      EXPECT_EQ(grid, start) << "anchor " << anchor << " side "
                             << static_cast<int>(side);
    }
  }
}

TEST(SplitGridTest, RemovedPageGoesToTheOneBefore) {
  SplitGrid grid = Grid({2, 1}, {0.5, 0.5}, {0.5, 0.5, 1});
  const size_t page = InsertPage(grid, 2, SplitSide::kLeft);
  EXPECT_EQ(grid.widths, (std::vector<double>{0.5, 0.25, 0.25}));
  RemovePage(grid, page);
  EXPECT_EQ(grid.widths, (std::vector<double>{0.75, 0.25}));

  grid = Grid({2, 1}, {0.5, 0.5}, {0.5, 0.5, 1});
  RemovePage(grid, InsertPage(grid, 1, SplitSide::kTop));
  EXPECT_EQ(grid.heights, (std::vector<double>{0.75, 0.25, 1}));
}

TEST(SplitGridTest, BoundsFillTheAreaWithGaps) {
  const SplitGrid grid = Grid({2, 1}, {0.5, 0.5}, {0.5, 0.5, 1});
  const std::vector<gfx::Rect> pages =
      PageBounds(grid, gfx::Rect(0, 0, 1006, 806), /*gap=*/6);
  ASSERT_EQ(pages.size(), 3u);
  EXPECT_EQ(pages[0], gfx::Rect(0, 0, 500, 400));
  EXPECT_EQ(pages[1], gfx::Rect(0, 406, 500, 400));
  EXPECT_EQ(pages[2], gfx::Rect(506, 0, 500, 806));
}

TEST(SplitGridTest, OddSizesStillFillExactly) {
  const SplitGrid grid = Grid({1, 1, 1}, {1, 1, 1}, {1, 1, 1});
  const std::vector<gfx::Rect> pages =
      PageBounds(grid, gfx::Rect(10, 20, 1001, 300), /*gap=*/8);
  ASSERT_EQ(pages.size(), 3u);
  EXPECT_EQ(pages[0].x(), 10);
  EXPECT_EQ(pages[2].right(), 1011);
  EXPECT_EQ(pages[1].x(), pages[0].right() + 8);
  EXPECT_EQ(pages[2].x(), pages[1].right() + 8);
}

TEST(SplitGridTest, DividersSitInTheGaps) {
  const SplitGrid grid = Grid({2, 1}, {0.5, 0.5}, {0.5, 0.5, 1});
  const std::vector<SplitDivider> dividers =
      Dividers(grid, gfx::Rect(0, 0, 1006, 806), /*gap=*/6);
  ASSERT_EQ(dividers.size(), 2u);
  EXPECT_TRUE(dividers[0].between_columns);
  EXPECT_EQ(dividers[0].bounds, gfx::Rect(500, 0, 6, 806));
  EXPECT_FALSE(dividers[1].between_columns);
  EXPECT_EQ(dividers[1].index, 0u);
  EXPECT_EQ(dividers[1].bounds, gfx::Rect(0, 400, 500, 6));
}

TEST(SplitGridTest, MovingADividerKeepsATenthEach) {
  const SplitGrid start = Grid({1, 1}, {0.5, 0.5}, {1, 1});
  const gfx::Rect area(0, 0, 1010, 500);
  const SplitDivider divider{true, 0, gfx::Rect()};
  SplitGrid grid = MoveDivider(start, divider, 100, area, /*gap=*/10);
  EXPECT_DOUBLE_EQ(grid.widths[0], 0.6);
  EXPECT_DOUBLE_EQ(grid.widths[1], 0.4);
  grid = MoveDivider(start, divider, -5000, area, 10);
  EXPECT_DOUBLE_EQ(grid.widths[0], 0.1);
  EXPECT_DOUBLE_EQ(grid.widths[1], 0.9);
}

TEST(SplitGridTest, StoreGridRoundTrips) {
  SplitTabVisualData data;
  StoreGrid(Grid({2}, {1}, {0.25, 0.75}), data);
  EXPECT_EQ(data.split_layout(), SplitTabLayout::kStacked);
  EXPECT_DOUBLE_EQ(data.split_ratio(), 0.25);
  EXPECT_TRUE(data.bro_grid().columns.empty());

  const SplitGrid four = Grid({2, 2}, {0.5, 0.5}, {0.5, 0.5, 0.5, 0.5});
  StoreGrid(four, data);
  EXPECT_EQ(GridOf(data, 4), four);
}

TEST(SplitGridTest, TextRoundTrips) {
  const SplitGrid grid = Grid({2, 1}, {0.6, 0.4}, {0.25, 0.75, 1});
  EXPECT_EQ(SerializeGrid(grid), "2,1;0.6,0.4;0.25,0.75,1");
  EXPECT_EQ(ParseGrid(SerializeGrid(grid)), grid);
}

TEST(SplitGridTest, BadTextIsRefused) {
  EXPECT_FALSE(ParseGrid(""));
  EXPECT_FALSE(ParseGrid("2,1;0.5,0.5"));
  EXPECT_FALSE(ParseGrid("2,1;0.5,0.5;0.5,0.5"));  // 3 pages, 2 heights.
  EXPECT_FALSE(ParseGrid("2,x;0.5,0.5;0.5,0.5,1"));
  EXPECT_FALSE(ParseGrid("1,1;0.5,-0.5;1,1"));
}

}  // namespace
}  // namespace bro
