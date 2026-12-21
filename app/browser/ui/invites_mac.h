#ifndef BRO_BROWSER_UI_INVITES_MAC_H_
#define BRO_BROWSER_UI_INVITES_MAC_H_

#include <string>

namespace bro {

// The invitation's code in the name of a Bro disk image open on this Mac
// (invites.h), or empty. Asks macOS for its open images: their files are not
// read (macOS would ask the user about the Downloads folder). Blocking.
std::string CodeOfOpenDiskImage();

}  // namespace bro

#endif  // BRO_BROWSER_UI_INVITES_MAC_H_
