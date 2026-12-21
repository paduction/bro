#ifndef BRO_BROWSER_UI_FILE_THUMBNAIL_H_
#define BRO_BROWSER_UI_FILE_THUMBNAIL_H_

#include "base/functional/callback_forward.h"

namespace base {
class FilePath;
}

namespace gfx {
class ImageSkia;
class Size;
}  // namespace gfx

namespace bro {

// A small picture of the file `path` (an image, a video's frame), made by
// macOS's Quick Look out of this process, to fill `size` (DIP) at 2x. `done`
// gets an empty image when there is none; on this sequence.
void FetchFileThumbnail(const base::FilePath& path,
                        const gfx::Size& size,
                        base::OnceCallback<void(gfx::ImageSkia)> done);

}  // namespace bro

#endif  // BRO_BROWSER_UI_FILE_THUMBNAIL_H_
