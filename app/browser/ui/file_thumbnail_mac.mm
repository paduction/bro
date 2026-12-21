#include "bro/browser/ui/file_thumbnail.h"

#import <AppKit/AppKit.h>
#import <QuickLookThumbnailing/QuickLookThumbnailing.h>

#include <algorithm>
#include <utility>

#include "base/apple/foundation_util.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/task/bind_post_task.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/image/image_skia.h"

namespace bro {

void FetchFileThumbnail(const base::FilePath& path,
                        const gfx::Size& size,
                        base::OnceCallback<void(gfx::ImageSkia)> done) {
  // Quick Look fits the picture in the box it is given: a square one of the
  // long side covers the tile for most shapes.
  const CGFloat side = std::max(size.width(), size.height()) * 1.5;
  QLThumbnailGenerationRequest* request = [[QLThumbnailGenerationRequest alloc]
        initWithFileAtURL:base::apple::FilePathToNSURL(path)
                     size:CGSizeMake(side, side)
                    scale:2
      representationTypes:QLThumbnailGenerationRequestRepresentationTypeThumbnail];
  __block base::OnceCallback<void(NSImage*)> reply =
      base::BindPostTaskToCurrentDefault(base::BindOnce(
          [](base::OnceCallback<void(gfx::ImageSkia)> done, NSImage* image) {
            std::move(done).Run(image ? gfx::Image(image).AsImageSkia()
                                      : gfx::ImageSkia());
          },
          std::move(done)));
  [QLThumbnailGenerator.sharedGenerator
      generateBestRepresentationForRequest:request
                         completionHandler:^(
                             QLThumbnailRepresentation* thumbnail,
                             NSError* error) {
                           if (reply) {
                             std::move(reply).Run(thumbnail.NSImage);
                           }
                         }];
}

}  // namespace bro
