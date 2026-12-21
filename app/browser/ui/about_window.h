#ifndef BRO_BROWSER_UI_ABOUT_WINDOW_H_
#define BRO_BROWSER_UI_ABOUT_WINDOW_H_

namespace bro {

// "À propos de Bro" (Bro › À propos de Bro): a small window with Bro's icon,
// its version, its updates (up to date, checked when; or the new version, to
// install or download) and a "Rechercher" button, then its author, website,
// engine and help. One at a time: shown again, it comes to the front.
void ShowAboutWindow();

}  // namespace bro

#endif  // BRO_BROWSER_UI_ABOUT_WINDOW_H_
