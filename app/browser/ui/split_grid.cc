#include "bro/browser/ui/split_grid.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "bro/browser/ui/bro_strings.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/accessibility/view_accessibility.h"

namespace bro {

namespace {

// No page gets under a tenth of its column's (or the zone's) room.
constexpr double kMinShare = 0.1;

size_t FirstPage(const SplitGrid& grid, size_t column) {
  size_t first = 0;
  for (size_t c = 0; c < column; ++c) {
    first += grid.columns[c];
  }
  return first;
}

size_t ColumnOf(const SplitGrid& grid, size_t page) {
  size_t first = 0;
  for (size_t c = 0; c < grid.columns.size(); ++c) {
    first += grid.columns[c];
    if (page < first) {
      return c;
    }
  }
  return grid.columns.size() - 1;
}

bool IsValid(const SplitGrid& grid, size_t pages) {
  if (grid.columns.empty() || grid.widths.size() != grid.columns.size() ||
      grid.heights.size() != pages) {
    return false;
  }
  size_t total = 0;
  for (int count : grid.columns) {
    if (count <= 0) {
      return false;
    }
    total += count;
  }
  return total == pages;
}

SplitGrid DefaultGrid(size_t pages) {
  SplitGrid grid;
  if (pages == 4) {
    grid.columns = {2, 2};
  } else {
    grid.columns.assign(std::max<size_t>(pages, 1), 1);
  }
  grid.widths.assign(grid.columns.size(), 1.0 / grid.columns.size());
  for (int count : grid.columns) {
    for (int r = 0; r < count; ++r) {
      grid.heights.push_back(1.0 / count);
    }
  }
  return grid;
}

// Cuts `length` from `start` into parts following `shares`, `gap` apart:
// each part's start and size. Rounded on the running total, so the parts
// and gaps fill `length` exactly.
std::vector<std::pair<int, int>> Segments(int start,
                                          int length,
                                          const std::vector<double>& shares,
                                          int gap) {
  std::vector<std::pair<int, int>> segments;
  const size_t count = shares.size();
  if (count == 0) {
    return segments;
  }
  double total = 0;
  for (double share : shares) {
    total += share;
  }
  const int room = std::max(0, length - gap * static_cast<int>(count - 1));
  double running = 0;
  int previous_end = 0;
  for (size_t i = 0; i < count; ++i) {
    running += total > 0 ? shares[i] / total : 1.0 / count;
    const int end = i + 1 == count
                        ? room
                        : static_cast<int>(std::lround(running * room));
    segments.emplace_back(start + previous_end + static_cast<int>(i) * gap,
                          end - previous_end);
    previous_end = end;
  }
  return segments;
}

std::vector<double> ColumnHeights(const SplitGrid& grid, size_t column) {
  const size_t first = FirstPage(grid, column);
  std::vector<double> heights;
  for (int r = 0; r < grid.columns[column]; ++r) {
    heights.push_back(grid.heights[first + r]);
  }
  return heights;
}

}  // namespace

SplitGrid GridOf(const split_tabs::SplitTabVisualData& visual_data,
                 size_t pages) {
  if (pages == 2) {
    const double ratio = std::clamp(visual_data.split_ratio(), 0.0, 1.0);
    SplitGrid grid;
    if (visual_data.split_layout() == split_tabs::SplitTabLayout::kStacked) {
      grid.columns = {2};
      grid.widths = {1};
      grid.heights = {ratio, 1 - ratio};
    } else {
      grid.columns = {1, 1};
      grid.widths = {ratio, 1 - ratio};
      grid.heights = {1, 1};
    }
    return grid;
  }
  if (pages > 2 && IsValid(visual_data.bro_grid(), pages)) {
    return visual_data.bro_grid();
  }
  return DefaultGrid(pages);
}

void StoreGrid(const SplitGrid& grid,
               split_tabs::SplitTabVisualData& visual_data) {
  if (PageCount(grid) != 2) {
    visual_data.set_bro_grid(grid);
    return;
  }
  if (grid.columns.size() == 2) {
    visual_data.set_split_layout(split_tabs::SplitTabLayout::kSideBySide);
    visual_data.set_split_ratio(grid.widths[0] /
                                (grid.widths[0] + grid.widths[1]));
  } else {
    visual_data.set_split_layout(split_tabs::SplitTabLayout::kStacked);
    visual_data.set_split_ratio(grid.heights[0] /
                                (grid.heights[0] + grid.heights[1]));
  }
  visual_data.set_bro_grid(SplitGrid());
}

size_t PageCount(const SplitGrid& grid) {
  size_t count = 0;
  for (int column : grid.columns) {
    count += column;
  }
  return count;
}

size_t InsertPage(SplitGrid& grid, size_t anchor, SplitSide side) {
  const size_t column = ColumnOf(grid, anchor);
  if (side == SplitSide::kTop || side == SplitSide::kBottom) {
    const double half = grid.heights[anchor] / 2;
    grid.heights[anchor] = half;
    const size_t page = side == SplitSide::kBottom ? anchor + 1 : anchor;
    grid.heights.insert(grid.heights.begin() + page, half);
    grid.columns[column]++;
    return page;
  }
  const double half = grid.widths[column] / 2;
  grid.widths[column] = half;
  const size_t new_column = side == SplitSide::kRight ? column + 1 : column;
  grid.columns.insert(grid.columns.begin() + new_column, 1);
  grid.widths.insert(grid.widths.begin() + new_column, half);
  const size_t page = FirstPage(grid, new_column);
  grid.heights.insert(grid.heights.begin() + page, 1.0);
  return page;
}

void RemovePage(SplitGrid& grid, size_t page) {
  const size_t column = ColumnOf(grid, page);
  const size_t row = page - FirstPage(grid, column);
  const double height = grid.heights[page];
  grid.heights.erase(grid.heights.begin() + page);
  grid.columns[column]--;
  if (grid.columns[column] > 0) {
    grid.heights[row > 0 ? page - 1 : page] += height;
    return;
  }
  const double width = grid.widths[column];
  grid.columns.erase(grid.columns.begin() + column);
  grid.widths.erase(grid.widths.begin() + column);
  if (!grid.widths.empty()) {
    grid.widths[column > 0 ? column - 1 : 0] += width;
  }
}

std::string SerializeGrid(const SplitGrid& grid) {
  std::vector<std::string> columns;
  for (int count : grid.columns) {
    columns.push_back(base::NumberToString(count));
  }
  auto shares = [](const std::vector<double>& values) {
    std::vector<std::string> parts;
    for (double value : values) {
      parts.push_back(base::NumberToString(value));
    }
    return base::JoinString(parts, ",");
  };
  return base::JoinString(columns, ",") + ";" + shares(grid.widths) + ";" +
         shares(grid.heights);
}

std::optional<SplitGrid> ParseGrid(std::string_view text) {
  const std::vector<std::string_view> parts = base::SplitStringPiece(
      text, ";", base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
  if (parts.size() != 3) {
    return std::nullopt;
  }
  SplitGrid grid;
  for (std::string_view part : base::SplitStringPiece(
           parts[0], ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL)) {
    int count = 0;
    if (!base::StringToInt(part, &count)) {
      return std::nullopt;
    }
    grid.columns.push_back(count);
  }
  for (auto [part, shares] : {std::pair(parts[1], &grid.widths),
                              std::pair(parts[2], &grid.heights)}) {
    for (std::string_view value : base::SplitStringPiece(
             part, ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL)) {
      double share = 0;
      if (!base::StringToDouble(value, &share) || share <= 0) {
        return std::nullopt;
      }
      shares->push_back(share);
    }
  }
  if (!IsValid(grid, PageCount(grid))) {
    return std::nullopt;
  }
  return grid;
}

std::vector<gfx::Rect> PageBounds(const SplitGrid& grid,
                                  const gfx::Rect& area,
                                  int gap) {
  std::vector<gfx::Rect> bounds;
  const std::vector<std::pair<int, int>> columns =
      Segments(area.x(), area.width(), grid.widths, gap);
  for (size_t c = 0; c < columns.size(); ++c) {
    for (const auto& [y, height] :
         Segments(area.y(), area.height(), ColumnHeights(grid, c), gap)) {
      bounds.emplace_back(columns[c].first, y, columns[c].second, height);
    }
  }
  return bounds;
}

std::vector<SplitDivider> Dividers(const SplitGrid& grid,
                                   const gfx::Rect& area,
                                   int gap) {
  std::vector<SplitDivider> dividers;
  const std::vector<std::pair<int, int>> columns =
      Segments(area.x(), area.width(), grid.widths, gap);
  for (size_t c = 0; c < columns.size(); ++c) {
    const auto& [x, width] = columns[c];
    if (c + 1 < columns.size()) {
      dividers.push_back(
          {true, c, gfx::Rect(x + width, area.y(), gap, area.height())});
    }
    const std::vector<std::pair<int, int>> rows =
        Segments(area.y(), area.height(), ColumnHeights(grid, c), gap);
    const size_t first = FirstPage(grid, c);
    for (size_t r = 0; r + 1 < rows.size(); ++r) {
      dividers.push_back(
          {false, first + r,
           gfx::Rect(x, rows[r].first + rows[r].second, width, gap)});
    }
  }
  return dividers;
}

SplitGrid MoveDivider(const SplitGrid& start,
                      const SplitDivider& divider,
                      int amount,
                      const gfx::Rect& area,
                      int gap) {
  SplitGrid grid = start;
  std::vector<double>& shares =
      divider.between_columns ? grid.widths : grid.heights;
  const size_t i = divider.index;
  if (i + 1 >= shares.size()) {
    return grid;
  }
  int length = area.width();
  int parts = static_cast<int>(grid.columns.size());
  double whole = 0;
  if (divider.between_columns) {
    for (double share : grid.widths) {
      whole += share;
    }
  } else {
    const size_t column = ColumnOf(grid, i);
    length = area.height();
    parts = grid.columns[column];
    for (double share : ColumnHeights(grid, column)) {
      whole += share;
    }
  }
  const int room = length - gap * (parts - 1);
  const double pair = shares[i] + shares[i + 1];
  if (room <= 0 || whole <= 0 || pair < 2 * kMinShare * whole) {
    return grid;
  }
  const double first =
      std::clamp(shares[i] + whole * amount / room, kMinShare * whole,
                 pair - kMinShare * whole);
  shares[i] = first;
  shares[i + 1] = pair - first;
  return grid;
}

SplitDividerView::SplitDividerView(ResizeCallback on_resize)
    : views::ResizeArea(this), on_resize_(std::move(on_resize)) {
  GetViewAccessibility().SetName(Tr(u"Redimensionner les pages"));
}

SplitDividerView::~SplitDividerView() = default;

void SplitDividerView::SetDivider(const SplitDivider& divider) {
  divider_ = divider;
  set_axis(divider.between_columns ? Axis::kHorizontal : Axis::kVertical);
}

void SplitDividerView::OnResize(int resize_amount, bool done_resizing) {
  on_resize_.Run(divider_, resize_amount, done_resizing);
}

BEGIN_METADATA(SplitDividerView)
END_METADATA

}  // namespace bro
