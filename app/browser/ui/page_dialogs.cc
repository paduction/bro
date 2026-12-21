#include "bro/browser/ui/page_dialogs.h"

#include <algorithm>

#include "chrome/browser/external_protocol/external_protocol_observer.h"
#include "components/web_modal/web_contents_modal_dialog_manager.h"
#include "content/public/browser/web_contents.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

// Below the top of the page.
constexpr int kDialogTop = 8;

}  // namespace

PageDialogs::PageDialogs(content::WebContents* contents,
                         views::WebView* web_view)
    : contents_(contents->GetWeakPtr()),
      web_view_(web_view),
      clicks_(std::make_unique<ExternalProtocolObserver>(contents)) {
  web_modal::WebContentsModalDialogManager::CreateForWebContents(contents);
  web_modal::WebContentsModalDialogManager::FromWebContents(contents)
      ->SetDelegate(this);
}

PageDialogs::~PageDialogs() {
  if (contents_) {
    auto* manager =
        web_modal::WebContentsModalDialogManager::FromWebContents(
            contents_.get());
    manager->CloseAllDialogs();
    manager->SetDelegate(nullptr);
  }
  observers_.Notify(&web_modal::ModalDialogHostObserver::OnHostDestroying);
}

bool PageDialogs::IsOpen() const {
  return contents_ && web_modal::WebContentsModalDialogManager::FromWebContents(
                          contents_.get())
                          ->IsDialogActive();
}

void PageDialogs::SetWebContentsBlocked(content::WebContents* web_contents,
                                        bool blocked) {
  // The dialog closed: the page has the keyboard again.
  const views::Widget* widget = web_view_->GetWidget();
  if (!blocked && widget && widget->IsActive()) {
    web_contents->Focus();
  }
}

web_modal::WebContentsModalDialogHost*
PageDialogs::GetWebContentsModalDialogHost(content::WebContents* web_contents) {
  return this;
}

bool PageDialogs::IsWebContentsVisible(content::WebContents* web_contents) {
  const views::Widget* widget = web_view_->GetWidget();
  return widget && widget->IsVisible();
}

gfx::NativeView PageDialogs::GetHostView() const {
  const views::Widget* widget = web_view_->GetWidget();
  return widget ? widget->GetNativeView() : gfx::NativeView();
}

gfx::Point PageDialogs::GetDialogPosition(const gfx::Size& size) {
  const gfx::Rect page =
      web_view_->ConvertRectToWidget(web_view_->GetLocalBounds());
  return gfx::Point(
      page.x() + std::max(0, (page.width() - size.width()) / 2),
      page.y() + kDialogTop);
}

gfx::Size PageDialogs::GetMaximumDialogSize() {
  return web_view_->size();
}

void PageDialogs::AddObserver(web_modal::ModalDialogHostObserver* observer) {
  observers_.AddObserver(observer);
}

void PageDialogs::RemoveObserver(web_modal::ModalDialogHostObserver* observer) {
  observers_.RemoveObserver(observer);
}

}  // namespace bro
