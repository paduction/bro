#include "bro/browser/ui/bro_icons.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "bro/browser/ui/bro_strings.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/color_filter.h"
#include "cc/paint/paint_image.h"
#include "cc/paint/paint_shader.h"
#include "third_party/skia/include/core/SkTileMode.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/text_utils.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/scoped_canvas.h"

namespace bro {

namespace {

// One element of an icon, as in the mockup's `svg()` helpers.
struct Shape {
  enum class Kind { kPath, kRect, kCircle };
  Kind kind;
  const char* d = nullptr;  // kPath
  float x = 0, y = 0, w = 0, h = 0, r = 0;  // kRect (r: corner), kCircle
  float stroke = 0;       // 0: the icon's 1.4; < 0: none (filled only)
  float fill_alpha = 0;   // > 0: also filled with currentColor at this alpha
};

Shape P(const char* d, float stroke = 0, float fill_alpha = 0) {
  return {Shape::Kind::kPath, d, 0, 0, 0, 0, 0, stroke, fill_alpha};
}
Shape R(float x, float y, float w, float h, float r) {
  return {Shape::Kind::kRect, nullptr, x, y, w, h, r};
}

// Filled with currentColor, no outline (the mockup's play, pause, next).
Shape F(const char* d) {
  return {Shape::Kind::kPath, d, 0, 0, 0, 0, 0, -1, 1};
}
Shape FR(float x, float y, float w, float h, float r) {
  return {Shape::Kind::kRect, nullptr, x, y, w, h, r, -1, 1};
}

Shape C(float cx, float cy, float r) {
  return {Shape::Kind::kCircle, nullptr, cx, cy, 0, 0, r};
}

constexpr float kFolderStroke = 0.95f;  // 1.2 px at 20 px.

std::vector<Shape> ShapesOf(Icon icon) {
  switch (icon) {
    case Icon::kBack:
      return {P("M10 3.5 5.5 8l4.5 4.5")};
    case Icon::kChevron:
      return {P("M6 4l4 4-4 4")};
    case Icon::kPlus:
      return {P("M8 3.5v9M3.5 8h9")};
    case Icon::kX:
      return {P("M4.5 4.5l7 7M11.5 4.5l-7 7")};
    case Icon::kMore:
      return {P("M3.5 8h.01M8 8h.01M12.5 8h.01", 2.2f)};
    case Icon::kPencil:
      return {P("M10.5 3 13 5.5 6 12.5H3.5V10z")};
    case Icon::kReload:
      return {P("M12.8 9.2A5 5 0 1 1 11.6 4.4"), P("M12.3 2.3v2.8H9.5")};
    case Icon::kMoon:
      return {P("M13.5 8.8A5.6 5.6 0 1 1 7.2 2.5a5 5 0 0 0 6.3 6.3z")};
    case Icon::kSplit:
      return {R(2, 3, 12, 10, 2), P("M8 3v10")};
    case Icon::kSplitH:
      return {R(2, 3, 12, 10, 2), P("M2 8h12")};
    case Icon::kUnsplit:
      return {R(2, 3, 12, 10, 2), P("M6 6.2 4.4 8 6 9.8M10 6.2 11.6 8 10 9.8")};
    case Icon::kNewWindow:
      return {R(1.5f, 5, 9, 8, 1.5f),
              P("M5 5V3.2c0-.4.3-.7.7-.7h7.6c.4 0 .7.3.7.7v6.6c0 .4-.3.7-.7."
                "7H10.5")};
    case Icon::kFolder:
      return {P("M2 4.6c0-.6.4-1.1 1-1.1h3.2l1.5 1.6H13c.6 0 1 .4 1 1v5.8c0 "
                ".6-.4 1.1-1 1.1H3c-.6 0-1-.5-1-1.1z")};
    case Icon::kFolderFilled:
      return {P("M2 4.6c0-.6.4-1.1 1-1.1h3.2l1.5 1.6H13c.6 0 1 .4 1 1v5.8c0 "
                ".6-.4 1.1-1 1.1H3c-.6 0-1-.5-1-1.1z",
                0, 0.22f)};
    case Icon::kPin:
      return {P("M6 2.5h4l-.6 4.2 2.1 2.1H4.5l2.1-2.1zM8 8.8v4.7")};
    case Icon::kTileSmall:
      return {R(3, 3, 4, 4, 1.2f), R(9, 3, 4, 4, 1.2f), R(3, 9, 4, 4, 1.2f),
              R(9, 9, 4, 4, 1.2f)};
    case Icon::kTileWide:
      return {R(3, 3, 10, 4, 1.2f), R(3, 9, 4, 4, 1.2f), R(9, 9, 4, 4, 1.2f)};
    case Icon::kTileBig:
      return {R(3, 3, 10, 10, 2)};
    case Icon::kBars:
      return {P("M3.5 13V9M8 13V3.5M12.5 13V7")};
    case Icon::kClean:
      return {P("M3 4.5h10M5 8h6M7 11.5h2")};
    case Icon::kMonitor:
      return {R(2, 2.5f, 12, 8.5f, 1.5f), P("M6 13.5h4M8 11v2.5")};
    case Icon::kClock:
      return {C(8, 8, 5.5f), P("M8 5.2V8l2 1.4")};
    case Icon::kSearch:
      return {C(7, 7, 4.5f), P("M10.5 10.5 13.5 13.5")};
    case Icon::kGlobe:
      return {C(8, 8, 5.5f), P("M2.5 8h11M8 2.5c1.8 2 1.8 9 0 11M8 2.5c-1.8 2-1.8 9 0 11")};
    case Icon::kShield:
      return {P("M8 1.8 13 3.6v4.2c0 3-2.2 5.2-5 6.4-2.8-1.2-5-3.4-5-6.4V3.6z")};
    case Icon::kShieldCheck:
      return {P("M8 1.8 13 3.6v4.2c0 3-2.2 5.2-5 6.4-2.8-1.2-5-3.4-5-6.4V3.6z"),
              P("M5.8 8.1 7.4 9.6l2.9-3")};
    case Icon::kFullscreen:
      return {P("M2.5 6V3.5a1 1 0 0 1 1-1H6M10 2.5h2.5a1 1 0 0 1 1 1V6"
                "M13.5 10v2.5a1 1 0 0 1-1 1H10M6 13.5H3.5a1 1 0 0 1-1-1V10")};
    case Icon::kDownload:
      return {P("M8 2.5v8M4.8 7.5 8 10.7l3.2-3.2M3 13.5h10")};
    case Icon::kCheck:
      return {P("M3.5 8.5 6.5 11.5 12.5 4.5")};
    case Icon::kPlay:
      return {F("M5 3.2v9.6c0 .4.4.6.7.4l7.2-4.8c.3-.2.3-.6 0-.8L5.7 "
                "2.8c-.3-.2-.7 0-.7.4z")};
    case Icon::kPause:
      return {FR(4, 3, 2.6f, 10, 0.8f), FR(9.4f, 3, 2.6f, 10, 0.8f)};
    case Icon::kNext:
      return {F("M3.5 3.4v9.2c0 .4.4.6.7.4l6.6-4.6c.3-.2.3-.6 0-.8L4.2 "
                "3c-.3-.2-.7 0-.7.4z"),
              FR(11.2f, 3, 1.8f, 10, 0.6f)};
    case Icon::kVolume:
      return {P("M2.5 6.2h2.2l3.1-2.7v9l-3.1-2.7H2.5z"),
              P("M10.6 5.6a3.4 3.4 0 0 1 0 4.8M12.4 3.9a5.8 5.8 0 0 1 0 8.2")};
    case Icon::kMute:
      return {P("M2.5 6.2h2.2l3.1-2.7v9l-3.1-2.7H2.5z"),
              P("M10.5 6.2l3.4 3.6M13.9 6.2l-3.4 3.6")};
    case Icon::kAudio:
      // The prototype's headphones (docs/design/etape-2).
      return {P("M3 10.5V8.2a5 5 0 0 1 10 0v2.3"), R(2.5f, 9.5f, 2.8f, 4, 1),
              R(10.7f, 9.5f, 2.8f, 4, 1)};
    case Icon::kExpand:
      return {P("M9.5 2.5h4v4M13.5 2.5 9.2 6.8M6.5 13.5h-4v-4M2.5 13.5l4.3-4.3")};
    case Icon::kToTab:
      return {R(2, 3, 12, 10, 2), P("M6.5 9.5 10 6M7.2 6H10v2.8")};
    case Icon::kVideo:
      return {R(1.8f, 3.5f, 12.4f, 9, 2), F("M6.7 6.1v3.8l3.1-1.9z")};
    case Icon::kLargeVideo:
      return {R(1.8f, 2.5f, 12.4f, 11, 1.8f), FR(4.3f, 5, 7.4f, 6, 1)};
    case Icon::kDock:
      return {R(1.8f, 3, 12.4f, 10, 2), P("M6 3v10"),
              P("M11.6 8H8.7M10 6.6 8.6 8l1.4 1.4")};
    case Icon::kArchive:
      return {R(2, 3, 12, 3.2f, 1),
              P("M3 6.2v6.3c0 .6.4 1 1 1h8c.6 0 1-.4 1-1V6.2"),
              P("M6.5 9h3")};
    case Icon::kSparkle:
      return {P("M6.5 3c.5 3 1.5 4 4.5 4.5-3 .5-4 1.5-4.5 4.5-.5-3-1.5-4-4.5-4.5"
                " 3-.5 4-1.5 4.5-4.5z"),
              P("M12.2 2v2.6M10.9 3.3h2.6")};
    case Icon::kForget:
      return {P("M2.8 4.5h10.4"), P("M6.2 4.5V3.2c0-.4.3-.7.7-.7h2.2c.4 0 .7.3.7.7v1.3"),
              P("M4.2 4.5l.6 8.3c0 .5.4.8.9.8h4.6c.5 0 .9-.3.9-.8l.6-8.3"),
              P("M6.8 7v4.2M9.2 7v4.2")};
    case Icon::kEye:
      return {P("M1.5 8S3.9 3.5 8 3.5 14.5 8 14.5 8 12.1 12.5 8 12.5 1.5 8 "
                "1.5 8z"),
              C(8, 8, 2)};
    case Icon::kEyeOff:
      return {P("M6.6 3.7c.4-.1.9-.2 1.4-.2 4.1 0 6.5 4.5 6.5 4.5s-.7 1.3-1.9 "
                "2.5M4.1 5C2.4 6.2 1.5 8 1.5 8s2.4 4.5 6.5 4.5c1.1 0 2.1-.3 "
                "2.9-.8"),
              P("M6.6 6.6a2 2 0 0 0 2.8 2.8"), P("M2.5 2.5l11 11")};
    case Icon::kImport:
      return {P("M8 2.5v7M5 6.8l3 3 3-3"),
              P("M2.5 10.5v2c0 .6.4 1 1 1h9c.6 0 1-.4 1-1v-2")};
    case Icon::kShare:
      return {P("M8 9.8v-8M5 4.8l3-3 3 3"),
              P("M3.5 8.5v4c0 .6.4 1 1 1h7c.6 0 1-.4 1-1v-4")};
    case Icon::kExtensions:
      return {R(2.5f, 2.5f, 4.5f, 4.5f, 1.2f), R(9, 2.5f, 4.5f, 4.5f, 1.2f),
              R(2.5f, 9, 4.5f, 4.5f, 1.2f), R(9, 9, 4.5f, 4.5f, 1.2f)};
    case Icon::kSettings:
      return {C(8, 8, 2.2f),
              P("M8 1.8v1.9M8 12.3v1.9M1.8 8h1.9M12.3 8h1.9M3.6 3.6 5 5M11 "
                "11l1.4 1.4M3.6 12.4 5 11M11 5l1.4-1.4")};
    case Icon::kTabs:
      // The first tab shown, two more under it.
      return {R(2.5f, 2.8f, 11, 4, 1.4f), P("M3.2 10h9.6M3.2 13.2h6.4")};
    case Icon::kLink:
      return {P("M7 9a2.6 2.6 0 0 0 3.7 0l2-2a2.6 2.6 0 0 0-3.7-3.7l-.8.8"),
              P("M9 7a2.6 2.6 0 0 0-3.7 0l-2 2A2.6 2.6 0 0 0 7 12.7l.8-.8")};
    case Icon::kCapture:
      return {P("M2.5 5.5v-2c0-.6.4-1 1-1h2M10.5 2.5h2c.6 0 1 .4 1 1v2M13.5 "
                "10.5v2c0 .6-.4 1-1 1h-2M5.5 13.5h-2c-.6 0-1-.4-1-1v-2"),
              C(8, 8, 2.3f)};
    case Icon::kLittleWindow:
      return {R(2, 2.5f, 12, 11, 2), R(6.5f, 7, 6, 5, 1)};
    case Icon::kKeyboard:
      return {R(1.8f, 4, 12.4f, 8, 1.8f),
              P("M4.6 6.7h.01M6.9 6.7h.01M9.1 6.7h.01M11.4 6.7h.01M5.8 9.5h4.4")};
    case Icon::kSliders:
      return {P("M2.5 5h6M12 5h1.5M2.5 11h1.5M8 11h5.5"), C(10.2f, 5, 1.7f),
              C(5.8f, 11, 1.7f)};
    case Icon::kCloud:
      return {P("M4.6 12.5h6.9a2.9 2.9 0 0 0 .5-5.76 4 4 0 0 0-7.7.9A2.45 "
                "2.45 0 0 0 4.6 12.5z")};
    case Icon::kTarget:
      return {C(8, 8, 5.5f), C(8, 8, 2)};
    case Icon::kUpDown:
      return {P("M5 6.2L8 3.4l3 2.8M5 9.8l3 2.8 3-2.8", 1.8f)};
    case Icon::kArrowRight:
      return {P("M3 8h10M9.5 4.5L13 8l-3.5 3.5")};
    case Icon::kUpdate:
      return {P("M12.8 6.2A5 5 0 1 0 13 9.2M13 3v3.4H9.6")};
    case Icon::kFilterAll:
      return {P("M3.5 4.5h9M3.5 8h9M3.5 11.5h9")};
    case Icon::kPip:
      return {R(2, 3, 12, 10, 2), R(8, 7.5f, 4, 3, 0.8f)};
    case Icon::kHome:
      return {P("M2.5 7.5 8 3l5.5 4.5V13H10V9.5H6V13H2.5z")};
    case Icon::kCase:
      return {R(2, 5, 12, 8, 1.5f), P("M5.5 5V3.5h5V5M2 8.5h12")};
    case Icon::kStar:
      return {P("M8 2.5l1.7 3.5 3.8.5-2.8 2.7.7 3.8L8 11.2 4.6 13l.7-3.8L2.5 "
                "6.5l3.8-.5z")};
    case Icon::kHeart:
      return {P("M8 13s-5-3-5-6.5A2.7 2.7 0 0 1 8 5a2.7 2.7 0 0 1 5 1.5C13 "
                "10 8 13 8 13z")};
    case Icon::kBook:
      return {P("M3 3.5h3.5A1.5 1.5 0 0 1 8 5v8a1.5 1.5 0 0 0-1.5-1.5H3zM13 "
                "3.5H9.5A1.5 1.5 0 0 0 8 5v8a1.5 1.5 0 0 1 1.5-1.5H13z")};
    case Icon::kCode:
      return {P("M5.5 4.5 2 8l3.5 3.5M10.5 4.5 14 8l-3.5 3.5")};
    case Icon::kPlane:
      return {P("M13.5 2.5 2.5 7l4.5 2 2 4.5zM7 9l6.5-6.5")};
    case Icon::kLeaf:
      return {P("M3 13C3 7 6.5 3 13 3c0 6.5-4 10-10 10zM3 13l5.5-5.5")};
    case Icon::kMusic:
      return {P("M6 12a1.5 1.5 0 1 1-3 0 1.5 1.5 0 0 1 3 0zM13 10.5a1.5 1.5 0 "
                "1 1-3 0 1.5 1.5 0 0 1 3 0zM6 12V4.5l7-1.5v7.5")};
    case Icon::kLock:
      return {P("M4.5 7h7A1.2 1.2 0 0 1 12.7 8.2v4A1.2 1.2 0 0 1 11.5 13.4h-7A"
                "1.2 1.2 0 0 1 3.3 12.2v-4A1.2 1.2 0 0 1 4.5 7z"),
              P("M5.3 7V5.2a2.7 2.7 0 0 1 5.4 0V7")};
    case Icon::kLockOpen:
      return {P("M4.5 7h7A1.2 1.2 0 0 1 12.7 8.2v4A1.2 1.2 0 0 1 11.5 13.4h-7A"
                "1.2 1.2 0 0 1 3.3 12.2v-4A1.2 1.2 0 0 1 4.5 7z"),
              P("M5.3 7V5.2a2.7 2.7 0 0 1 5.1-1.2")};
    case Icon::kCookie:
      return {P("M13.5 8A5.5 5.5 0 1 1 8 2.5a2.6 2.6 0 0 0 2.7 2.8A2.6 2.6 0 "
                "0 0 13.5 8z"),
              P("M6 6.6h.01M6.6 10.2h.01M9.7 9.5h.01", 1.9f)};
    case Icon::kFolderClosed:
      return {P("M2 4.6c0-.6.5-1.1 1.1-1.1H6c.3 0 .6.1.8.3L8 5.1h4.9c.6 0 "
                "1.1.5 1.1 1.1v5.6c0 .6-.5 1.1-1.1 1.1H3.1c-.6 0-1.1-.5-1.1-"
                "1.1z",
                kFolderStroke, 0.18f)};
    case Icon::kFolderOpen:
      // The back (its fill stops at the flap), then the flap.
      return {P("M2 11V4.6c0-.6.5-1.1 1.1-1.1H6c.3 0 .6.1.8.3L8 5.1h3.7c.6 0 "
                "1.1.5 1.1 1.1V7.2H4.8c-.5 0-.9.3-1 .7z",
                -1, 0.10f),
              P("M2 11.6V4.6c0-.6.5-1.1 1.1-1.1H6c.3 0 .6.1.8.3L8 5.1h3.7c.6 0 "
                "1.1.5 1.1 1.1V7.2",
                kFolderStroke),
              P("M4.8 7.2h8.4c.7 0 1.2.7 1 1.4l-1.1 3.5c-.2.5-.6.8-1.1.8H3.1"
                "c-.7 0-1.2-.7-1-1.4L3.8 7.9c.1-.4.5-.7 1-.7z",
                kFolderStroke, 0.22f)};
    case Icon::kBrush:
      return {P("M6.9 7.6 12 2.5a1.1 1.1 0 0 1 1.5 1.5L8.4 9.1"),
              P("M6.6 7.7c-1.6-.2-2.8.8-3 2.3-.1 1.2-.6 2-1.6 2.4 2.7 1.3 "
                "6.2.5 6.5-2.2.1-1.3-.6-2.3-1.9-2.5z")};
    case Icon::kLibrary:
      return {R(2, 3, 3.1f, 10.2f, 0.9f), R(5.1f, 3, 3.1f, 10.2f, 0.9f),
              P("M9.6 4.5 12.1 3.8 14.5 12.4 12 13.1z")};
    case Icon::kImage:
      return {R(2, 3, 12, 10, 1.6f), C(5.6f, 6.4f, 1),
              P("M2.4 11.4 5.9 8.6 8.2 10.4 10.8 7.8 13.8 10.6")};
    case Icon::kPerson:
      return {C(8, 5.2f, 2.6f), P("M2.9 13.4a5.1 4.6 0 0 1 10.2 0")};
    case Icon::kDuplicate:
      return {R(5.5f, 5.5f, 8, 8, 1.8f),
              P("M3.6 10.5c-.6 0-1.1-.5-1.1-1.1V4.3c0-1 .8-1.8 1.8-1.8h5.1c.6 "
                "0 1.1.5 1.1 1.1")};
    case Icon::kUnpin:
      return {P("M6 2.5h4l-.6 4.2 2.1 2.1H4.5l2.1-2.1zM8 8.8v4.7"),
              P("M2.8 2.8l10.4 10.4")};
    case Icon::kReturn:
      return {P("M5.8 3.5 2.7 6.6l3.1 3.1"),
              P("M3 6.6h6.9a3.2 3.2 0 0 1 0 6.4H7.2")};
    case Icon::kPhone:
      return {R(4.5f, 1.8f, 7, 12.4f, 1.8f), P("M7.3 12h1.4")};
    case Icon::kSwap:
      return {P("M3 5.5h9.5M10 3l2.5 2.5L10 8"),
              P("M13 10.5H3.5M6 8l-2.5 2.5L6 13")};
  }
}

// A minimal SVG path parser: the commands the mockup uses (M L H V C S A Z,
// absolute and relative), with SVG's compact number syntax ("-.6.4").
class PathParser {
 public:
  explicit PathParser(std::string_view d) : d_(d) {}

  SkPath Parse() {
    char command = 0;
    while (true) {
      SkipSeparators();
      if (i_ >= d_.size()) {
        break;
      }
      if (std::isalpha(static_cast<unsigned char>(d_[i_]))) {
        command = d_[i_++];
      } else if (command == 'M') {
        command = 'L';  // Pairs after a move are lines.
      } else if (command == 'm') {
        command = 'l';
      }
      if (!Step(command)) {
        break;
      }
      // "S" reflects the previous curve's control point, or none.
      const char upper = std::toupper(static_cast<unsigned char>(command));
      if (upper != 'C' && upper != 'S') {
        last_control_ = current_;
      }
    }
    return builder_.detach();
  }

 private:
  char Peek() const { return i_ < d_.size() ? d_[i_] : '\0'; }

  void SkipSeparators() {
    while (std::isspace(static_cast<unsigned char>(Peek())) || Peek() == ',') {
      ++i_;
    }
  }

  float Number() {
    SkipSeparators();
    const size_t start = i_;
    if (Peek() == '-' || Peek() == '+') {
      ++i_;
    }
    bool dot = false;
    while (std::isdigit(static_cast<unsigned char>(Peek())) ||
           (Peek() == '.' && !dot)) {
      dot |= Peek() == '.';
      ++i_;
    }
    double value = 0;
    base::StringToDouble(d_.substr(start, i_ - start), &value);
    return static_cast<float>(value);
  }

  // Arc flags can be written without separators ("0 0 1" or "001").
  bool Flag() {
    SkipSeparators();
    const bool set = Peek() == '1';
    ++i_;
    return set;
  }

  bool Step(char command) {
    const bool relative = std::islower(static_cast<unsigned char>(command));
    const SkPoint origin = relative ? current_ : SkPoint{0, 0};
    switch (std::toupper(static_cast<unsigned char>(command))) {
      case 'M': {
        current_ = origin + SkPoint{Number(), Number()};
        start_ = current_;
        builder_.moveTo(current_);
        return true;
      }
      case 'L': {
        current_ = origin + SkPoint{Number(), Number()};
        builder_.lineTo(current_);
        return true;
      }
      case 'H': {
        current_.fX = origin.fX + Number();
        builder_.lineTo(current_);
        return true;
      }
      case 'V': {
        current_.fY = origin.fY + Number();
        builder_.lineTo(current_);
        return true;
      }
      case 'C': {
        const SkPoint c1 = origin + SkPoint{Number(), Number()};
        const SkPoint c2 = origin + SkPoint{Number(), Number()};
        current_ = origin + SkPoint{Number(), Number()};
        builder_.cubicTo(c1, c2, current_);
        last_control_ = c2;
        return true;
      }
      case 'S': {
        const SkPoint c1 = current_ + (current_ - last_control_);
        const SkPoint c2 = origin + SkPoint{Number(), Number()};
        current_ = origin + SkPoint{Number(), Number()};
        builder_.cubicTo(c1, c2, current_);
        last_control_ = c2;
        return true;
      }
      case 'A': {
        const float rx = Number();
        const float ry = Number();
        const float rotation = Number();
        const bool large = Flag();
        const bool sweep = Flag();
        current_ = origin + SkPoint{Number(), Number()};
        builder_.arcTo({rx, ry}, rotation,
                       large ? SkPathBuilder::kLarge_ArcSize
                             : SkPathBuilder::kSmall_ArcSize,
                       sweep ? SkPathDirection::kCW : SkPathDirection::kCCW,
                       current_);
        return true;
      }
      case 'Z': {
        builder_.close();
        current_ = start_;
        return true;
      }
    }
    return false;
  }

  std::string_view d_;
  size_t i_ = 0;
  SkPathBuilder builder_;
  SkPoint current_{0, 0};
  SkPoint start_{0, 0};
  SkPoint last_control_{0, 0};
};

}  // namespace

void PaintFileGlyph(gfx::Canvas* canvas,
                    const gfx::RectF& bounds,
                    SkColor color,
                    bool dark,
                    std::u16string_view label) {
  // linear-gradient(160deg, #F1F2F6, #DADCE4), darker on a dark material.
  const float radius = bounds.width() * (label.empty() ? 0.17f : 0.18f);
  const SkPoint points[] = {
      SkPoint::Make(bounds.x() + bounds.width() * 0.33f, bounds.y()),
      SkPoint::Make(bounds.right() - bounds.width() * 0.33f, bounds.bottom())};
  const SkColor4f colors[] = {
      SkColor4f::FromColor(dark ? SkColorSetRGB(0x5A, 0x5C, 0x63)
                                : SkColorSetRGB(0xF1, 0xF2, 0xF6)),
      SkColor4f::FromColor(dark ? SkColorSetRGB(0x43, 0x45, 0x4C)
                                : SkColorSetRGB(0xDA, 0xDC, 0xE4))};
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setShader(cc::PaintShader::MakeLinearGradient(
      points, colors, nullptr, 2, SkTileMode::kClamp));
  canvas->DrawRoundRect(bounds, radius, flags);
  flags.setShader(nullptr);
  flags.setColor(color);
  if (label.empty()) {
    // .mini-file::after: inset 3 px, 5 px high, 3 px from the bottom.
    const float inset = bounds.width() / 6;
    canvas->DrawRoundRect(
        gfx::RectF(bounds.x() + inset, bounds.bottom() - inset - bounds.height() / 4.4f,
                   bounds.width() - 2 * inset, bounds.height() / 4.4f),
        1.5f, flags);
    return;
  }
  // .file span: 7.5 px bold white, 1 px × 3 px padding, 4 px from the bottom.
  const gfx::FontList font = gfx::FontList().DeriveWithSizeDelta(
      static_cast<int>(bounds.height() * 0.23f) - gfx::FontList().GetFontSize())
                                 .DeriveWithWeight(gfx::Font::Weight::BOLD);
  const std::u16string text(label);
  const float text_width = gfx::GetStringWidthF(text, font);
  const float badge_width = std::min(bounds.width() - 2, text_width + 6);
  const float badge_height = font.GetHeight() * 0.85f;
  const gfx::RectF badge(bounds.CenterPoint().x() - badge_width / 2,
                         bounds.bottom() - 4 - badge_height, badge_width,
                         badge_height);
  canvas->DrawRoundRect(badge, 3, flags);
  canvas->DrawStringRectWithFlags(
      text, font, SK_ColorWHITE, gfx::ToEnclosingRect(badge),
      gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

void PaintNewsDot(gfx::Canvas* canvas,
                  const gfx::PointF& center,
                  bool dark,
                  float radius) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  // systemRed.
  flags.setColor(dark ? SkColorSetRGB(0xFF, 0x45, 0x3A)
                      : SkColorSetRGB(0xFF, 0x3B, 0x30));
  canvas->DrawCircle(center, radius, flags);
}

void ClipNewsDotGap(gfx::Canvas* canvas,
                    const gfx::PointF& center,
                    float radius) {
  canvas->sk_canvas()->clipPath(
      SkPath::Circle(center.x(), center.y(), radius + 1.5f),
      SkClipOp::kDifference, /*do_anti_alias=*/true);
}

void PaintIcon(gfx::Canvas* canvas,
               Icon icon,
               const gfx::RectF& bounds,
               SkColor color) {
  const float scale = bounds.width() / 16.0f;
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
  flags.setStrokeJoin(cc::PaintFlags::kRound_Join);
  for (const Shape& shape : ShapesOf(icon)) {
    SkPath path;
    switch (shape.kind) {
      case Shape::Kind::kPath:
        path = PathParser(shape.d).Parse();
        break;
      case Shape::Kind::kRect:
        path = SkPath::RRect(SkRRect::MakeRectXY(
            SkRect::MakeXYWH(shape.x, shape.y, shape.w, shape.h), shape.r,
            shape.r));
        break;
      case Shape::Kind::kCircle:
        path = SkPath::Circle(shape.x, shape.y, shape.r);
        break;
    }
    path = path.makeTransform(SkMatrix::Scale(scale, scale)
                                  .postTranslate(bounds.x(), bounds.y()));
    if (shape.fill_alpha > 0) {
      flags.setStyle(cc::PaintFlags::kFill_Style);
      flags.setColor(SkColorSetA(color, SkColorGetA(color) * shape.fill_alpha));
      canvas->DrawPath(path, flags);
    }
    if (shape.stroke < 0) {
      continue;
    }
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setColor(color);
    flags.setStrokeWidth((shape.stroke ? shape.stroke : 1.4f) * scale);
    canvas->DrawPath(path, flags);
  }
}

const std::vector<std::pair<std::string, std::u16string>>& SpaceIconNames() {
  static const base::NoDestructor<
      std::vector<std::pair<std::string, std::u16string>>>
      names({{"dot", TrIn(u"icône", u"Pastille")},
             {"home", TrIn(u"icône", u"Maison")},
             {"case", TrIn(u"icône", u"Travail")},
             {"star", TrIn(u"icône", u"Étoile")},
             {"heart", TrIn(u"icône", u"Cœur")},
             {"book", TrIn(u"icône", u"Lecture")},
             {"code", TrIn(u"icône", u"Code")},
             {"plane", TrIn(u"icône", u"Voyage")},
             {"leaf", TrIn(u"icône", u"Nature")},
             {"music", TrIn(u"icône", u"Musique")}});
  return *names;
}

std::optional<Icon> SpaceIconFromName(std::string_view name) {
  static constexpr std::pair<std::string_view, Icon> kIcons[] = {
      {"home", Icon::kHome},   {"case", Icon::kCase},  {"star", Icon::kStar},
      {"heart", Icon::kHeart}, {"book", Icon::kBook},  {"code", Icon::kCode},
      {"plane", Icon::kPlane}, {"leaf", Icon::kLeaf},  {"music", Icon::kMusic},
  };
  for (const auto& [key, icon] : kIcons) {
    if (key == name) {
      return icon;
    }
  }
  return std::nullopt;
}

constexpr std::string_view kEmojiPrefix = "emoji:";

std::u16string SpaceEmoji(std::string_view name) {
  if (!name.starts_with(kEmojiPrefix)) {
    return std::u16string();
  }
  return base::UTF8ToUTF16(name.substr(kEmojiPrefix.size()));
}

std::string SpaceEmojiName(std::u16string_view emoji) {
  return std::string(kEmojiPrefix) + base::UTF16ToUTF8(emoji);
}

void PaintEmoji(gfx::Canvas* canvas,
                const std::u16string& emoji,
                const gfx::FontList& font,
                const gfx::PointF& center,
                bool grey) {
  // Drawn apart first, at the screen's scale, to find its picture's pixels.
  const int box = 2 * font.GetHeight();
  gfx::Canvas apart(gfx::Size(box, box), canvas->image_scale(),
                    /*is_opaque=*/false);
  apart.DrawColor(SK_ColorTRANSPARENT, SkBlendMode::kSrc);
  apart.DrawStringRectWithFlags(emoji, font, SK_ColorBLACK,
                                gfx::Rect(box, box),
                                gfx::Canvas::TEXT_ALIGN_CENTER |
                                    gfx::Canvas::NO_SUBPIXEL_RENDERING |
                                    gfx::Canvas::NO_ELLIPSIS);
  SkBitmap bitmap = apart.GetBitmap();
  int left = bitmap.width(), right = -1, top = bitmap.height(), bottom = -1;
  for (int y = 0; y < bitmap.height(); ++y) {
    for (int x = 0; x < bitmap.width(); ++x) {
      if (SkColorGetA(bitmap.getColor(x, y)) > 8) {
        left = std::min(left, x);
        right = std::max(right, x);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
      }
    }
  }
  if (right < 0) {
    return;
  }
  // In pixels, so that the picture lands on whole ones.
  gfx::ScopedCanvas scoped(canvas);
  const float scale = canvas->UndoDeviceScaleFactor();
  cc::PaintFlags flags;
  if (grey) {
    // Luminance (Rec. 709) in each channel.
    static constexpr float kGrey[20] = {
        0.2126f, 0.7152f, 0.0722f, 0, 0,  //
        0.2126f, 0.7152f, 0.0722f, 0, 0,  //
        0.2126f, 0.7152f, 0.0722f, 0, 0,  //
        0,       0,       0,       1, 0};
    flags.setColorFilter(cc::ColorFilter::MakeMatrix(kGrey));
  }
  canvas->sk_canvas()->drawImage(
      cc::PaintImage::CreateFromBitmap(std::move(bitmap)),
      std::round(center.x() * scale - (left + right + 1) / 2.0f),
      std::round(center.y() * scale - (top + bottom + 1) / 2.0f),
      SkSamplingOptions(), &flags);
}

}  // namespace bro
