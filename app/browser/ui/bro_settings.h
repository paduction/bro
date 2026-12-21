#ifndef BRO_BROWSER_UI_BRO_SETTINGS_H_
#define BRO_BROWSER_UI_BRO_SETTINGS_H_

namespace views {
class Widget;
}

namespace bro {

class SpacesController;

// "Réglages de Bro" (Bro › Réglages de Bro…, ⌘, or the command bar): Bro's
// own settings, beside Chromium's (chrome://settings, "Réglages avancés…"),
// drawn after the mockup (docs/design, "Bro - Réglages avancés macOS"): a
// sidebar of panes, General (updates, the archive delay), iCloud (sync),
// Import (Arc, another browser, passwords), Focus, Links (from other apps),
// each in grouped cards. One window at a time: shown again, it comes to the
// front.
void ShowBroSettings(SpacesController* controller);
// The same, on one of its pages.
enum class SettingsPage {
  kAppearance,
  // Its part about Bro's icon.
  kAppIcon,
  kAssistants,
  kFilters,
  kICloud,
  kImport,
  kIntelligence,
  kShortcuts,
};
void ShowBroSettingsAt(SpacesController* controller, SettingsPage page);

// macOS (bro_settings_mac.mm): the content under a transparent title bar,
// the traffic lights over the sidebar.
void PrepareSettingsWindow(views::Widget* widget);

}  // namespace bro

#endif  // BRO_BROWSER_UI_BRO_SETTINGS_H_
