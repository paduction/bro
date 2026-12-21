#ifndef BRO_BROWSER_UI_DEV_SNAPSHOT_H_
#define BRO_BROWSER_UI_DEV_SNAPSHOT_H_

namespace base {
class FilePath;
}

namespace views {
class Widget;
}

namespace bro {

// Development aid: paints `widget`'s views, and the popups over it (menus,
// command bar), in software into a PNG at `path`. Works without a screen
// (locked session, display asleep), unlike a window capture. Web pages are
// not painted (their content comes from another process).
void SaveWidgetSnapshot(views::Widget* widget, const base::FilePath& path);

}  // namespace bro

#endif  // BRO_BROWSER_UI_DEV_SNAPSHOT_H_
