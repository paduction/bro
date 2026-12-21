#ifndef BRO_BROWSER_UI_CAPTURE_H_
#define BRO_BROWSER_UI_CAPTURE_H_

#include "base/files/file_path.h"

class BrowserView;

namespace bro {

// Capture (like Arc's), ⇧⌘2 or the command bar: the window's pages dim under
// a crosshair; drag over a page to capture an area of it, or click a page
// (↵: the shown one) for all of it as it shows; Esc cancels. The image goes
// to the clipboard, and a card at the bottom of the window shows it with
// "Enregistrer" (a PNG in Downloads, shown in the Finder).
void StartCapture(BrowserView* browser_view);

// macOS (capture_mac.mm): the Finder, `file` selected.
void RevealInFinder(const base::FilePath& file);

}  // namespace bro

#endif  // BRO_BROWSER_UI_CAPTURE_H_
