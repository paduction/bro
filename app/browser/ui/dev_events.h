#ifndef BRO_BROWSER_UI_DEV_EVENTS_H_
#define BRO_BROWSER_UI_DEV_EVENTS_H_

#include <string>

namespace views {
class Widget;
}

namespace bro {

// Development aid: --bro-event-test="T:ACTION;T:ACTION…" sends real macOS
// events to `widget`'s window, T seconds after the call (from the window's
// creation), so that clicks, drags and keys go the way the user's do (AppKit,
// text input, Views). Works with the screen locked. Actions, in window
// coordinates (DIP, top-left origin):
//   down X,Y · drag X,Y · up X,Y · hover X,Y (to Views: AppKit would not
//   track them, nor hover a window in the background)
//   move X,Y · click X,Y · dblclick X,Y · sclick X,Y (⇧-click)
//   mclick X,Y (the middle button), rclick X,Y (the right one)
//   wclick NAME X,Y (in the window whose widget is named NAME)
//   wheelleft X,Y · wheelright X,Y (a notch of a mouse's sideways wheel)
//   wheeldown X,Y · wheelup X,Y (ten lines of its usual wheel)
//   swipeleft X,Y · swiperight X,Y (two fingers sideways on a trackpad)
//   key NAME (space, return, escape, tab, a…z) · text STRING
//   shortcut ctrl+shift+d (the Mac's keyboard layout)
//   wshortcut NAME KEYS · wkeys NAME KEYS (to the window whose widget is
//   named NAME; wkeys: sent to it directly, Bro may be in the background)
//   cmd LETTER (⌘ and that letter: the menu's shortcuts)
//   shot PATH (a --bro-snapshot capture, popups included)
//   wshot NAME PATH (the same, of the window whose widget is named NAME)
//   close NAME (the red button of the window whose widget is named NAME)
//   zoom NAME, fill NAME (as a double click on that window's title bar, by
//   the system's setting)
//   front, back (orders the window over or under the other apps' ones)
//   menu TITLE (chooses that item of the main menu; its start is enough)
// "@X,Y" is in our front-most window (the onboarding) instead.
// Each event is logged ("Bro event-test: …"; needs --enable-logging=stderr).
void RunEventTest(views::Widget* widget, const std::string& script);

}  // namespace bro

#endif  // BRO_BROWSER_UI_DEV_EVENTS_H_
