#include "bro/browser/ui/page_fetcher.h"

#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/i18n/icu_string_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "bro/browser/ai/link_safety.h"
#include "bro/browser/ui/bro_strings.h"
#include "chrome/browser/browser_process.h"
#include "net/base/load_flags.h"
#include "net/http/http_request_headers.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "net/url_request/redirect_info.h"
#include "services/data_decoder/public/cpp/decode_image.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image_skia_rep.h"

namespace bro {

namespace {

constexpr size_t kMaxPageSize = 1024 * 1024;
constexpr size_t kMaxImageSize = 3 * 1024 * 1024;
constexpr base::TimeDelta kTimeout = base::Seconds(8);

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("bro_page_fetcher", R"(
      semantics {
        sender: "Bro link previews and watched pages"
        description:
          "Reads a page without opening it: the link the user holds Shift "
          "over, to show its title, its image and a summary made on this "
          "Mac; or a page the user asked to watch for changes."
        trigger:
          "Shift held over a link for a moment; for a watched page, every "
          "hour to every day, as chosen."
        data: "None: a plain GET of the page's address, without cookies."
        destination: WEBSITE
      }
      policy {
        cookies_allowed: NO
        setting: "Bro's settings, General, Apple Intelligence."
        policy_exception_justification: "Not implemented yet."
      })");

std::unique_ptr<network::SimpleURLLoader> MakeLoader(const GURL& url,
                                                     const char* accept) {
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->load_flags = net::LOAD_DO_NOT_SAVE_COOKIES | net::LOAD_BYPASS_CACHE;
  request->headers.SetHeader(net::HttpRequestHeaders::kAccept, accept);
  request->headers.SetHeader(net::HttpRequestHeaders::kAcceptLanguage,
                             IsFrench() ? "fr,en;q=0.5" : "en");
  std::unique_ptr<network::SimpleURLLoader> loader =
      network::SimpleURLLoader::Create(std::move(request), kTrafficAnnotation);
  // A public name may still lead to the router: checked when connecting, for
  // each redirect too.
  loader->SetURLLoaderFactoryOptions(
      network::mojom::kURLLoadOptionBlockLocalRequest);
  loader->SetTimeoutDuration(kTimeout);
  return loader;
}

// The text in UTF-8, whatever the page is in, then what it says.
ai::PageText Read(std::string body, std::string charset) {
  if (charset.empty()) {
    charset = ai::DeclaredCharset(body);
  }
  charset = base::ToLowerASCII(charset);
  if (charset == "iso-8859-1" || charset == "latin1" || charset == "ascii" ||
      charset == "us-ascii") {
    charset = "windows-1252";  // As browsers read them.
  }
  std::u16string text;
  if (charset.empty() || charset == "utf-8" || charset == "utf8" ||
      !base::CodepageToUTF16(body, charset.c_str(),
                             base::OnStringConversionError::SUBSTITUTE,
                             &text)) {
    if (base::IsStringUTF8(body)) {
      return ai::ReadPage(body);
    }
    text = base::UTF8ToUTF16(body);  // Wrong bytes replaced.
  }
  return ai::ReadPage(base::UTF16ToUTF8(text));
}

}  // namespace

PageFetcher::PageFetcher(const GURL& url, Done done) : done_(std::move(done)) {
  if (ai::RefusalFor(url, u"") != ai::LinkRefusal::kNone) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&PageFetcher::Finish,
                                  weak_factory_.GetWeakPtr(), Page()));
    return;
  }
  loader_ = MakeLoader(url, "text/html,application/xhtml+xml");
  // A page that says no (401, 404) still says it. Cut at the limit, or when
  // too slow: its start is enough.
  loader_->SetAllowHttpErrorResults(true);
  loader_->SetAllowPartialResults(true);
  loader_->SetOnRedirectCallback(base::BindRepeating(
      [](base::WeakPtr<PageFetcher> self, const GURL& url_before_redirect,
         const net::RedirectInfo& info, const network::mojom::URLResponseHead&,
         std::vector<std::string>*) {
        // Where a page to sign in leads to is worth telling; it is a plain
        // page all the same.
        if (self && (info.new_method != "GET" ||
                     ai::RefusalFor(info.new_url, u"") !=
                         ai::LinkRefusal::kNone) &&
            !(ai::IsSignInAddress(info.new_url) &&
              ai::IsPublicWebAddress(info.new_url))) {
          self->Finish(Page());
        }
      },
      weak_factory_.GetWeakPtr()));
  loader_->SetOnResponseStartedCallback(base::BindOnce(
      [](base::WeakPtr<PageFetcher> self, const GURL&,
         const network::mojom::URLResponseHead& head) {
        if (self && head.mime_type != "text/html" &&
            head.mime_type != "application/xhtml+xml") {
          self->Finish(Page());
        }
      },
      weak_factory_.GetWeakPtr()));
  loader_->DownloadToString(
      g_browser_process->shared_url_loader_factory().get(),
      base::BindOnce(&PageFetcher::OnLoaded, weak_factory_.GetWeakPtr()),
      kMaxPageSize);
}

PageFetcher::~PageFetcher() = default;

void PageFetcher::Finish(Page page) {
  loader_.reset();
  if (done_) {
    std::move(done_).Run(std::move(page));  // May delete this.
  }
}

void PageFetcher::OnLoaded(std::optional<std::string> body) {
  const network::mojom::URLResponseHead* head = loader_->ResponseInfo();
  if (!body || body->empty() || !head) {
    Finish(Page());
    return;
  }
  Page page;
  page.ok = true;
  page.status = head->headers ? head->headers->response_code() : 0;
  page.final_url = loader_->GetFinalURL();
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&Read, std::move(*body), head->charset),
      base::BindOnce(
          [](base::WeakPtr<PageFetcher> self, Page page,
             ai::PageText content) {
            if (self) {
              page.content = std::move(content);
              self->Finish(std::move(page));
            }
          },
          weak_factory_.GetWeakPtr(), std::move(page)));
}

std::unique_ptr<network::SimpleURLLoader> FetchPageImage(
    const GURL& url,
    base::OnceCallback<void(gfx::ImageSkia image)> done) {
  if (!ai::IsPublicWebAddress(url)) {
    return nullptr;
  }
  std::unique_ptr<network::SimpleURLLoader> loader =
      MakeLoader(url, "image/webp,image/png,image/jpeg,image/*;q=0.8");
  loader->DownloadToString(
      g_browser_process->shared_url_loader_factory().get(),
      base::BindOnce(
          [](base::OnceCallback<void(gfx::ImageSkia)> done,
             std::optional<std::string> body) {
            if (!body || body->empty()) {
              std::move(done).Run(gfx::ImageSkia());
              return;
            }
            data_decoder::DecodeImageIsolated(
                base::as_byte_span(*body),
                data_decoder::mojom::ImageCodec::kDefault,
                /*shrink_to_fit=*/true, data_decoder::kDefaultMaxSizeInBytes,
                gfx::Size(),
                base::BindOnce(
                    [](base::OnceCallback<void(gfx::ImageSkia)> done,
                       const SkBitmap& bitmap) {
                      std::move(done).Run(
                          bitmap.isNull()
                              ? gfx::ImageSkia()
                              : gfx::ImageSkia(gfx::ImageSkiaRep(bitmap, 1)));
                    },
                    std::move(done)));
          },
          std::move(done)),
      kMaxImageSize);
  return loader;
}

}  // namespace bro
