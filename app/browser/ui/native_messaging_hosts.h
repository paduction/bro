// Extensions that talk to a Mac app (1Password, Bitwarden, Proton Pass…)
// reach it through native messaging: a manifest in the browser's
// NativeMessagingHosts folder names the app's helper. The apps write it for
// the browsers they know (Chrome, Arc, Edge…), never for Bro: without it
// the extension stays cut from its app (1Password's stays locked while the
// app is unlocked). Bro links into its own folder the manifests these
// browsers have; 1Password's is written when none has it.

#ifndef BRO_BROWSER_UI_NATIVE_MESSAGING_HOSTS_H_
#define BRO_BROWSER_UI_NATIVE_MESSAGING_HOSTS_H_

namespace bro {

// Once per run, in the background.
void EnsureNativeMessagingHosts();

}  // namespace bro

#endif  // BRO_BROWSER_UI_NATIVE_MESSAGING_HOSTS_H_
