#ifndef BRO_BROWSER_SPACES_IMPORT_ROOT_H_
#define BRO_BROWSER_SPACES_IMPORT_ROOT_H_

#include "base/files/file_path.h"

namespace bro::spaces {

// Development aid: --bro-import-root=DIR imports from a made-up home folder
// (scripts/fake-browsers.py makes one), never from the real browsers nor the
// real keychain: the fake browsers' secrets are read in DIR/keychain.json.
inline constexpr char kImportRootSwitch[] = "bro-import-root";

// The folder that holds Library/…: the user's home, or --bro-import-root.
base::FilePath ImportHome();
// Whether --bro-import-root replaces the home.
bool IsImportRootFake();

}  // namespace bro::spaces

#endif  // BRO_BROWSER_SPACES_IMPORT_ROOT_H_
