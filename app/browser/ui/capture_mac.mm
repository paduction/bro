#include "bro/browser/ui/capture.h"

#import <AppKit/AppKit.h>

#include "base/apple/foundation_util.h"

namespace bro {

void RevealInFinder(const base::FilePath& file) {
  [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[
    base::apple::FilePathToNSURL(file)
  ]];
}

}  // namespace bro
