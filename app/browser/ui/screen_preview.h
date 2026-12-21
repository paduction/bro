#ifndef BRO_BROWSER_UI_SCREEN_PREVIEW_H_
#define BRO_BROWSER_UI_SCREEN_PREVIEW_H_

#include <cstdint>

namespace views {
class Widget;
}

namespace bro {

// While the pointer is on a "Plein écran" choice: the screen that would
// receive the video glows, a purple gradient along its edges (over every
// window, letting clicks through). One at a time; `context` is the window
// showing the choice.
void ShowScreenPreview(views::Widget* context, int64_t display_id);
void HideScreenPreview();

}  // namespace bro

#endif  // BRO_BROWSER_UI_SCREEN_PREVIEW_H_
