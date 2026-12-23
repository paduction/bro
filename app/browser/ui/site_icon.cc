#include "bro/browser/ui/site_icon.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "bro/browser/profiles/space_profiles.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "net/base/load_flags.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/data_decoder/public/cpp/decode_image.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "third_party/blink/public/mojom/favicon/favicon_url.mojom.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_rep.h"
#include "url/gurl.h"

namespace bro {

namespace {

// Favicons are 16 px; Bro asks for twice that, for Retina screens.
constexpr int kFaviconSize = 16;
constexpr size_t kMaxIconSize = 256 * 1024;

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("bro_site_icon", R"(
      semantics {
        sender: "Bro site icons"
        description:
          "Reads a site's /favicon.ico, shown for its favorites, pinned sites "
          "and tabs instead of the icon its pages draw (which may carry an "
          "unread count)."
        trigger: "A site shown in the sidebar, once per site and session."
        data: "None: a plain request, without cookies."
        destination: WEBSITE
      }
      policy {
        cookies_allowed: NO
        setting: "None."
        policy_exception_justification: "Not implemented yet."
      })");

// One entry per site: its icon once fetched (empty if it has none), and who
// waits for it meanwhile.
struct StableIcon {
  bool done = false;
  ui::ImageModel image;
  std::vector<base::OnceClosure> waiting;
  std::unique_ptr<network::SimpleURLLoader> loader;
};

std::map<std::string, StableIcon>& StableIcons() {
  static base::NoDestructor<std::map<std::string, StableIcon>> icons;
  return *icons;
}

void StableIconDone(const std::string& origin, ui::ImageModel image) {
  StableIcon& icon = StableIcons()[origin];
  icon.done = true;
  icon.image = std::move(image);
  icon.loader.reset();
  std::vector<base::OnceClosure> waiting = std::move(icon.waiting);
  for (base::OnceClosure& ready : waiting) {
    std::move(ready).Run();
  }
}

void OnStableIconLoaded(const std::string& origin,
                        std::optional<std::string> body) {
  if (!body || body->empty()) {
    StableIconDone(origin, ui::ImageModel());
    return;
  }
  // An .ico holds several sizes: the one closest to a Retina large tile's.
  data_decoder::DecodeImageIsolated(
      base::as_byte_span(*body), data_decoder::mojom::ImageCodec::kDefault,
      /*shrink_to_fit=*/false, data_decoder::kDefaultMaxSizeInBytes,
      gfx::Size(4 * kFaviconSize, 4 * kFaviconSize),
      base::BindOnce(
          [](std::string origin, const SkBitmap& bitmap) {
            // Under 32 px (YouTube's is 16) it would blur on a Retina
            // screen: the page's own icon then.
            if (bitmap.isNull() || bitmap.width() < 2 * kFaviconSize ||
                bitmap.width() != bitmap.height()) {
              StableIconDone(origin, ui::ImageModel());
              return;
            }
            const float scale =
                static_cast<float>(bitmap.width()) / kFaviconSize;
            StableIconDone(origin,
                           ui::ImageModel::FromImageSkia(gfx::ImageSkia(
                               gfx::ImageSkiaRep(bitmap, scale))));
          },
          origin));
}

// LargeSiteIcon(): kept from 64 px (under that, the favicon does as well)
// to 160 (twice the large tile's 80 px on a Retina screen).
constexpr int kLargeMinSize = 64;
constexpr int kLargeMaxSize = 160;

// One entry per site: read from disk first, then (none there) downloaded
// through a tab of the site; done, with its icon or none.
struct LargeIcon {
  enum class State { kNew, kReading, kNotOnDisk, kDownloading, kDone };
  State state = State::kNew;
  ui::ImageModel image;
  std::vector<base::OnceClosure> waiting;
};

std::map<std::string, LargeIcon>& LargeIcons() {
  static base::NoDestructor<std::map<std::string, LargeIcon>> icons;
  return *icons;
}

// "<profile>/Bro Site Icons 2/https_www.youtube.com_443.png". The first
// folder, "Bro Site Icons", may hold another site's icon (taken from a tab
// that had gone elsewhere): deleted, the icons fetched again.
constexpr char kLargeIconsDir[] = "Bro Site Icons 2";
constexpr char kOldLargeIconsDir[] = "Bro Site Icons";

base::FilePath LargeIconPath(Profile* profile, const GURL& origin) {
  std::string name = base::StrCat(
      {origin.scheme(), "_", origin.host(), "_",
       base::NumberToString(origin.EffectiveIntPort())});
  for (char& c : name) {
    if (!base::IsAsciiAlphaNumeric(c) && c != '.' && c != '-' && c != '_') {
      c = '_';
    }
  }
  return profile->GetPath()
      .AppendASCII(kLargeIconsDir)
      .AppendASCII(name + ".png");
}

ui::ImageModel LargeIconImage(const SkBitmap& bitmap) {
  // At the scale that makes it a 16 px favicon, as the others.
  return ui::ImageModel::FromImageSkia(gfx::ImageSkia(gfx::ImageSkiaRep(
      bitmap, static_cast<float>(bitmap.width()) / kFaviconSize)));
}

void LargeIconSettled(const std::string& origin,
                      LargeIcon::State state,
                      ui::ImageModel image) {
  LargeIcon& icon = LargeIcons()[origin];
  icon.state = state;
  icon.image = std::move(image);
  std::vector<base::OnceClosure> waiting = std::move(icon.waiting);
  for (base::OnceClosure& ready : waiting) {
    std::move(ready).Run();
  }
}

void OnLargeIconRead(const std::string& origin,
                     std::optional<std::string> data) {
  // Written by Bro (below), from a bitmap the page's renderer decoded.
  SkBitmap bitmap;
  if (data) {
    bitmap = gfx::PNGCodec::Decode(base::as_byte_span(*data));
  }
  if (bitmap.isNull() || bitmap.width() < kLargeMinSize) {
    LargeIconSettled(origin, LargeIcon::State::kNotOnDisk, ui::ImageModel());
    return;
  }
  LargeIconSettled(origin, LargeIcon::State::kDone, LargeIconImage(bitmap));
}

void OnLargeIconDownloaded(const std::string& origin,
                           base::FilePath path,
                           int id,
                           int http_status_code,
                           const GURL& image_url,
                           const std::vector<SkBitmap>& bitmaps,
                           const std::vector<gfx::Size>& sizes) {
  // An .ico or a resized image may hold several: the largest square one.
  const SkBitmap* best = nullptr;
  for (const SkBitmap& bitmap : bitmaps) {
    if (bitmap.width() == bitmap.height() &&
        (!best || bitmap.width() > best->width())) {
      best = &bitmap;
    }
  }
  if (!best || best->width() < kLargeMinSize) {
    LargeIconSettled(origin, LargeIcon::State::kDone, ui::ImageModel());
    return;
  }
  if (!path.empty()) {
    if (std::optional<std::vector<uint8_t>> png =
            gfx::PNGCodec::EncodeBGRASkBitmap(*best,
                                              /*discard_transparency=*/false)) {
      base::ThreadPool::PostTask(
          FROM_HERE,
          {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
           base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
          base::BindOnce(
              [](base::FilePath path, std::vector<uint8_t> png) {
                if (base::CreateDirectory(path.DirName())) {
                  base::WriteFile(path, png);
                }
              },
              std::move(path), std::move(*png)));
    }
  }
  LargeIconSettled(origin, LargeIcon::State::kDone, LargeIconImage(*best));
}

// The largest icon the pages of `contents` declare, if 64 px or more: a
// touch icon without sizes is taken as Apple's 180 px, a vector one
// (sizes="any") as large as needed.
std::optional<GURL> LargestDeclaredIcon(content::WebContents* contents) {
  std::optional<GURL> best;
  int best_size = kLargeMinSize - 1;
  for (const blink::mojom::FaviconURLPtr& candidate :
       contents->GetFaviconURLs()) {
    if (candidate->is_default_icon || !candidate->icon_url.is_valid()) {
      continue;
    }
    int size = 0;
    if (candidate->icon_sizes.empty()) {
      size = candidate->icon_type == blink::mojom::FaviconIconType::kFavicon
                 ? 0
                 : 180;
    }
    for (const gfx::Size& declared : candidate->icon_sizes) {
      size = std::max(size, declared.IsEmpty()
                                ? kLargeMaxSize
                                : std::max(declared.width(),
                                           declared.height()));
    }
    if (size > best_size) {
      best_size = size;
      best = candidate->icon_url;
    }
  }
  return best;
}

}  // namespace

bool IsSameSite(const GURL& a, const GURL& b) {
  auto host = [](const GURL& url) {
    std::string_view host = url.host();
    return base::StartsWith(host, "www.") ? host.substr(4) : host;
  };
  return a.SchemeIsHTTPOrHTTPS() && a.scheme() == b.scheme() &&
         host(a) == host(b);
}

ui::ImageModel StableSiteIcon(Profile* profile,
                              const GURL& url,
                              base::OnceClosure ready) {
  if (!profile || !url.SchemeIsHTTPOrHTTPS()) {
    return ui::ImageModel();
  }
  const GURL origin = url.GetWithEmptyPath();
  StableIcon& icon = StableIcons()[origin.spec()];
  if (icon.done) {
    return icon.image;
  }
  if (ready) {
    icon.waiting.push_back(std::move(ready));
  }
  if (icon.loader) {
    return ui::ImageModel();
  }
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = origin.Resolve("/favicon.ico");
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->load_flags = net::LOAD_DO_NOT_SAVE_COOKIES;
  icon.loader = network::SimpleURLLoader::Create(std::move(request),
                                                 kTrafficAnnotation);
  icon.loader->DownloadToString(
      profile->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&OnStableIconLoaded, origin.spec()), kMaxIconSize);
  return ui::ImageModel();
}

namespace {

// In the first of `profiles` that knows the site.
void FetchSiteIconIn(std::vector<base::WeakPtr<Profile>> profiles,
                     const GURL& url,
                     base::OnceCallback<void(ui::ImageModel)> done,
                     base::CancelableTaskTracker* tracker) {
  favicon::FaviconService* service = nullptr;
  while (!service && !profiles.empty()) {
    if (profiles.front()) {
      service = FaviconServiceFactory::GetForProfile(
          profiles.front().get(), ServiceAccessType::EXPLICIT_ACCESS);
    }
    profiles.erase(profiles.begin());
  }
  if (!service || !url.is_valid()) {
    std::move(done).Run(ui::ImageModel());
    return;
  }
  service->GetRawFaviconForPageURL(
      url,
      {favicon_base::IconType::kFavicon, favicon_base::IconType::kTouchIcon,
       favicon_base::IconType::kTouchPrecomposedIcon,
       favicon_base::IconType::kWebManifestIcon},
      2 * kFaviconSize, /*fallback_to_host=*/true,
      base::BindOnce(
          // `tracker` cancels this when it goes.
          [](std::vector<base::WeakPtr<Profile>> others, const GURL& url,
             base::OnceCallback<void(ui::ImageModel)> done,
             base::CancelableTaskTracker* tracker,
             const favicon_base::FaviconRawBitmapResult& result) {
            SkBitmap bitmap;
            if (result.is_valid()) {
              bitmap = gfx::PNGCodec::Decode(*result.bitmap_data);
            }
            if (bitmap.isNull() || bitmap.width() <= 0) {
              FetchSiteIconIn(std::move(others), url, std::move(done), tracker);
              return;
            }
            // At the scale that makes it a 16 px favicon.
            const float scale =
                static_cast<float>(bitmap.width()) / kFaviconSize;
            std::move(done).Run(ui::ImageModel::FromImageSkia(
                gfx::ImageSkia(gfx::ImageSkiaRep(bitmap, scale))));
          },
          std::move(profiles), url, std::move(done),
          base::Unretained(tracker)),
      tracker);
}

}  // namespace

void FetchSiteIcon(Profile* profile,
                   const GURL& url,
                   base::OnceCallback<void(ui::ImageModel)> done,
                   base::CancelableTaskTracker* tracker) {
  // A site whose icon only another Space's profile knows has it too.
  std::vector<base::WeakPtr<Profile>> all = {profile->GetWeakPtr()};
  for (Profile* other : profiles::Loaded(profiles::WindowProfileOf(profile))) {
    if (other != profile) {
      all.push_back(other->GetWeakPtr());
    }
  }
  FetchSiteIconIn(std::move(all), url, std::move(done), tracker);
}

ui::ImageModel LargeSiteIcon(Profile* profile,
                             const GURL& url,
                             content::WebContents* contents,
                             base::OnceClosure ready) {
  if (!profile || !url.SchemeIsHTTPOrHTTPS()) {
    return ui::ImageModel();
  }
  const GURL origin = url.GetWithEmptyPath();
  LargeIcon& icon = LargeIcons()[origin.spec()];
  switch (icon.state) {
    case LargeIcon::State::kDone:
      return icon.image;
    case LargeIcon::State::kNew:
      if (profile->IsOffTheRecord()) {
        icon.state = LargeIcon::State::kNotOnDisk;
        break;
      }
      icon.state = LargeIcon::State::kReading;
      // The old folder, once per profile.
      if (static base::NoDestructor<std::set<base::FilePath>> cleaned;
          cleaned->insert(profile->GetPath()).second) {
        base::ThreadPool::PostTask(
            FROM_HERE,
            {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
             base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
            base::BindOnce(base::IgnoreResult(&base::DeletePathRecursively),
                           profile->GetPath().AppendASCII(kOldLargeIconsDir)));
      }
      base::ThreadPool::PostTaskAndReplyWithResult(
          FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
          base::BindOnce(
              [](base::FilePath path) -> std::optional<std::string> {
                std::string data;
                if (!base::ReadFileToStringWithMaxSize(path, &data,
                                                       kMaxIconSize)) {
                  return std::nullopt;
                }
                return data;
              },
              LargeIconPath(profile, origin)),
          base::BindOnce(&OnLargeIconRead, origin.spec()));
      break;
    case LargeIcon::State::kReading:
    case LargeIcon::State::kDownloading:
    case LargeIcon::State::kNotOnDisk:
      break;
  }
  if (ready) {
    icon.waiting.push_back(std::move(ready));
  }
  // Not on disk: from the tab, once its pages have declared their icons;
  // only while it shows the site (a favorite's tab may have gone to another
  // one, whose icon would be kept as this site's).
  if (icon.state != LargeIcon::State::kNotOnDisk || !contents ||
      !IsSameSite(contents->GetLastCommittedURL(), origin)) {
    return ui::ImageModel();
  }
  const std::optional<GURL> icon_url = LargestDeclaredIcon(contents);
  if (!icon_url) {
    return ui::ImageModel();
  }
  icon.state = LargeIcon::State::kDownloading;
  contents->DownloadImage(
      *icon_url, /*is_favicon=*/true,
      gfx::Size(kLargeMaxSize, kLargeMaxSize), kLargeMaxSize,
      /*bypass_cache=*/false,
      base::BindOnce(&OnLargeIconDownloaded, origin.spec(),
                     profile->IsOffTheRecord() ? base::FilePath()
                                               : LargeIconPath(profile, origin)));
  return ui::ImageModel();
}

}  // namespace bro
