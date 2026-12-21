// BroSync's C interface (ios/Packages/BroKit/Sources/BroSyncC): the iCloud
// sync shared with Bro for iPhone (docs/SYNC.md), built by
// scripts/build-brosync.sh into a static library. Everything on the main
// thread; states as JSON in the prefs' format (bro.spaces, bro.favorites).

#ifndef BRO_BROWSER_SYNC_BRO_SYNC_C_H_
#define BRO_BROWSER_SYNC_BRO_SYNC_C_H_

#include <stdbool.h>

extern "C" {

// The app's state as JSON, malloc'd (the library frees it), or NULL.
typedef char* (*BroSyncGetState)(void* context);
// The merged state to adopt, and the ids the first sync changed ({old: new}).
typedef void (*BroSyncAdopt)(void* context, const char* state, const char* ids);
// The status or the other devices changed.
typedef void (*BroSyncChanged)(void* context);
// Tabs other devices sent here: [{"url", "title", "from"}].
typedef void (*BroSyncTabsReceived)(void* context, const char* tabs_json);

// macOS 14 or later (CloudKit's sync engine).
bool bro_sync_available(void);
// NULL before macOS 14. `store_path`: the sync's own state file.
void* bro_sync_create(const char* store_path,
                      void* context,
                      BroSyncGetState get_state,
                      BroSyncAdopt adopt,
                      BroSyncChanged changed,
                      BroSyncTabsReceived received);
void bro_sync_destroy(void* sync);
void bro_sync_start(void* sync);
// Off: stops and forgets the sync state (nothing local is lost).
void bro_sync_stop(void* sync);
// The state changed; `tabs_json`: this Mac's open tabs, or NULL.
void bro_sync_local_changed(void* sync, const char* tabs_json);
void bro_sync_now(void* sync);
// Sends a tab to `device` (an id from the status's devices).
void bro_sync_send_tab(void* sync,
                       const char* device,
                       const char* url,
                       const char* title);
// Deletes Bro's data from iCloud: done, the status says "erased" (the sync
// stopped, here and then on the other devices); else "failed".
void bro_sync_delete_cloud_data(void* sync);
void bro_sync_clear_history(void* sync);
// Deletes these pages from the history everywhere: `urls_json`, [url].
void bro_sync_delete_visits(void* sync, const char* urls_json);
void bro_sync_store_now(void* sync);
// {"state": "starting|syncing|up_to_date|no_account|full|failed|erased|
// off|unavailable", "date", "message", "devices": [{"device", "name", "kind",
// "updated", "tabs": [{"url", "title", "space"}]}]}: free with
// bro_sync_free().
char* bro_sync_status(void* sync);
void bro_sync_free(char* text);

}  // extern "C"

#endif  // BRO_BROWSER_SYNC_BRO_SYNC_C_H_
