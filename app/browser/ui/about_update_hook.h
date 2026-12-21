#ifndef BRO_BROWSER_UI_ABOUT_UPDATE_HOOK_H_
#define BRO_BROWSER_UI_ABOUT_UPDATE_HOOK_H_

#include <string>

#include "base/callback_list.h"
#include "base/functional/callback.h"

// "À propos de Bro" (chrome://settings/help) shows Bro's version and Bro's
// own updates (update_checker.h): Chrome's updater, which it asked, is not
// in Bro. Dependency-light: Chromium's About page calls it.
namespace bro {

enum class AboutUpdateStatus {
  kNone,      // Nothing to say (a development build).
  kChecking,
  kUpdating,  // Downloading in the background.
  kUpToDate,
  kFailed,    // `message` says what.
  kMessage,   // A newer version: `message` says what to do.
};
using AboutUpdateCallback =
    base::RepeatingCallback<void(AboutUpdateStatus status,
                                 const std::u16string& message)>;
// Checks, reports, then reports again while the subscription lives.
using AboutUpdateHandler =
    base::RepeatingCallback<base::CallbackListSubscription(
        AboutUpdateCallback callback)>;

// Set once, by the update checker.
void SetAboutUpdateHandler(AboutUpdateHandler handler);

// Without a handler: kNone.
base::CallbackListSubscription CheckForAboutUpdate(
    AboutUpdateCallback callback);

// Bro › À propos de Bro: Bro's own window (about_window.h) rather than the
// standard panel. Set once, by the first Bro window; false without it.
void SetAboutWindowShower(base::RepeatingClosure shower);
bool MaybeShowAboutWindow();

// "2026.11.3.2315" (the Info.plist's BroVersion), empty for a development
// build.
std::string BroVersion();

}  // namespace bro

#endif  // BRO_BROWSER_UI_ABOUT_UPDATE_HOOK_H_
