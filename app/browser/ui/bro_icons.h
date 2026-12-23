#ifndef BRO_BROWSER_UI_BRO_ICONS_H_
#define BRO_BROWSER_UI_BRO_ICONS_H_

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "third_party/skia/include/core/SkColor.h"

namespace gfx {
class Canvas;
class FontList;
class PointF;
class RectF;
}  // namespace gfx

namespace bro {

// The mockup's line icons (docs/design/etape-1/BroWindow.dc.html, `IC` and
// `SPI`): 16×16 design units, 1.4 stroke, round caps and joins.
enum class Icon {
  kBack,
  kChevron,
  kPlus,
  kX,
  kMore,
  kPencil,
  kReload,
  kMoon,
  kSplit,
  kSplitH,
  kUnsplit,
  kNewWindow,
  kFolder,
  kFolderFilled,
  kPin,
  kTileSmall,
  kTileWide,
  kTileBig,
  kBars,
  kClean,
  kMonitor,
  kClock,
  kSearch,
  kGlobe,
  kShield,       // The address field's.
  kShieldCheck,  // The mockup's shieldLg.
  // Not in the mockup's set: a window with a small one inset (PiP), the
  // four corners of full screen.
  kPip,
  kFullscreen,
  kDownload,  // The mockup's download (its bottom bar).
  kCheck,
  // The Space title's open tabs filter (the prototype's fAll and fOpen).
  kFilterAll,
  // The prototype's update card (upd), its screens menu (mon is kMonitor).
  kUpdate,
  // The Picture-in-Picture window's (docs/design/pip-video.png and
  // pip-lecteur-audio.png): play, pause and next are filled; kAudio the
  // prototype's headphones (the audio player), kVideo a screen with a play
  // sign (back to the video).
  kPlay,
  kPause,
  kNext,
  kVolume,
  kMute,
  kAudio,
  kExpand,
  kToTab,
  kVideo,
  // The video large on a screen (the PiP's "Grand").
  kLargeVideo,
  // "Ancrer dans la barre latérale": a window, its sidebar and an arrow into
  // it (the prototype's `dock`).
  kDock,
  // Not in the mockup's set either: the archive's box (the sidebar's
  // bottom), an eye (the link preview), an arrow into a tray (imports).
  kArchive,
  kEye,
  kEyeOff,
  kImport,
  // A bin ("Oublier ce site").
  kForget,
  // Two sparkles (the AI assistants).
  kSparkle,
  // A gear (Réglages de Bro), its Raccourcis pane: a keyboard.
  kSettings,
  kKeyboard,
  // The extensions row's toggle (the mockup's IC.ext): four rounded squares.
  kExtensions,
  // A chain link (copy the link), a selection's corners around a lens
  // (screen capture), a window coming out of the corner (Little Bro).
  kTabs,
  kLink,
  kCapture,
  kLittleWindow,
  // Réglages de Bro's (docs/design, "Bro - Réglages avancés macOS"): its
  // panes (sliders, a cloud, a target), the popup buttons' up-down chevrons
  // and the rules' arrow.
  kSliders,
  kCloud,
  kTarget,
  kUpDown,
  kArrowRight,
  // An arrow out of a tray (share, the mockup's).
  kShare,
  // Space icons.
  kHome,
  kCase,
  kStar,
  kHeart,
  kBook,
  kCode,
  kPlane,
  kLeaf,
  kMusic,
  // The site menu's: the connection (closed, open) and the cookies.
  kLock,
  kLockOpen,
  kCookie,
  // A folder's row in the sidebar, drawn at 20 px: a finer line.
  kFolderClosed,
  kFolderOpen,
  // A brush (a site's Boost).
  kBrush,
  // Books on a shelf (the library), a picture.
  kLibrary,
  kImage,
  // A head and shoulders (a Space's profile).
  kPerson,
  // The tabs' menu: two sheets (duplicate), a pin crossed out, an arrow
  // turning back (a pinned site's link), a phone.
  kDuplicate,
  kUnpin,
  kReturn,
  kPhone,
  // Two arrows (a split's pages change sides).
  kSwap,
};

// Draws `icon` scaled into `bounds` (square) in `color`.
void PaintIcon(gfx::Canvas* canvas,
               Icon icon,
               const gfx::RectF& bounds,
               SkColor color);

// A tab's or favorite's news (a new mail, a notification): macOS's red
// badge dot, centered on `center`.
void PaintNewsDot(gfx::Canvas* canvas,
                  const gfx::PointF& center,
                  bool dark,
                  float radius = 3.5f);
// Over an icon, the dot sits in a gap cut in the icon (whatever is behind
// shows through it, the button's background): call this, in a saved
// canvas, before painting the icon.
void ClipNewsDotGap(gfx::Canvas* canvas,
                    const gfx::PointF& center,
                    float radius = 3.5f);

// The shelf's file (docs/design/proposition-etagere.html, `.file`): a sheet
// with a soft gradient, rounded, and a band of `color` at its bottom; with
// `label` ("PDF"), the band is a badge holding it.
void PaintFileGlyph(gfx::Canvas* canvas,
                    const gfx::RectF& bounds,
                    SkColor color,
                    bool dark,
                    std::u16string_view label = {});

// Space icons, by the name stored in prefs, with their French label, in the
// mockup's order ("dot", the plain pastille, first).
const std::vector<std::pair<std::string, std::u16string>>& SpaceIconNames();
// nullopt for "dot", empty or unknown names.
std::optional<Icon> SpaceIconFromName(std::string_view name);
// A Space can show an emoji instead: stored as "emoji:🌿".
std::u16string SpaceEmoji(std::string_view name);
std::string SpaceEmojiName(std::u16string_view emoji);
// Draws `emoji` in `font` centered on `center` by what it shows: the emoji
// font's pictures stand off its text box (left of it, and high).
// `grey`: in shades of grey (a Space not shown).
void PaintEmoji(gfx::Canvas* canvas,
                const std::u16string& emoji,
                const gfx::FontList& font,
                const gfx::PointF& center,
                bool grey = false);

}  // namespace bro

#endif  // BRO_BROWSER_UI_BRO_ICONS_H_
