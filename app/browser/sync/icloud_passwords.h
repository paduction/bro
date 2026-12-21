// iCloud Passwords in Bro Mac (docs/SYNC.md §6): Apple's extension for
// Chromium browsers fills in the passwords of the Mac's Passwords app (and
// the iPhone's). It talks to Apple's helper through native messaging,
// whose manifest macOS installs for Chrome only; Bro links it into its own
// NativeMessagingHosts folder at launch.

#ifndef BRO_BROWSER_SYNC_ICLOUD_PASSWORDS_H_
#define BRO_BROWSER_SYNC_ICLOUD_PASSWORDS_H_

namespace bro::sync {

// The extension in the Chrome Web Store.
inline constexpr char kICloudPasswordsExtensionUrl[] =
    "https://chromewebstore.google.com/detail/icloud-passwords/"
    "pejdijmoenmkgeppbflobdenhhabjlaj";

// Once per run, in the background: links Apple's manifest into Bro's
// NativeMessagingHosts folder when macOS has the helper.
void EnsureICloudPasswordsHost();

// macOS has Apple's helper (the extension can work); known once
// EnsureICloudPasswordsHost's background task has looked.
bool HasICloudPasswordsHelper();

}  // namespace bro::sync

#endif  // BRO_BROWSER_SYNC_ICLOUD_PASSWORDS_H_
