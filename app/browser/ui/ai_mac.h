#ifndef BRO_BROWSER_UI_AI_MAC_H_
#define BRO_BROWSER_UI_AI_MAC_H_

namespace views {
class Widget;
}

namespace bro {

// macOS's low power mode ("Mode économie d'énergie") is on.
bool IsLowPowerMode();

// The pointer goes through `widget`, to the window under it.
void IgnorePointer(views::Widget* widget);

}  // namespace bro

#endif  // BRO_BROWSER_UI_AI_MAC_H_
