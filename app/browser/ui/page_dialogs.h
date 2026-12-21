#ifndef BRO_BROWSER_UI_PAGE_DIALOGS_H_
#define BRO_BROWSER_UI_PAGE_DIALOGS_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "components/web_modal/web_contents_modal_dialog_host.h"
#include "components/web_modal/web_contents_modal_dialog_manager_delegate.h"

class ExternalProtocolObserver;

namespace views {
class WebView;
}

namespace bro {

// What a page shown outside the tabs (Little Bro, Lookout) needs to open
// links to other apps (figma://, an app's sign-in…), as a tab does:
// Chromium's dialogs over the page ("Open Figma?"; without them such a link
// is dropped silently), and a click in the page allowing the next link.
// Destroyed before the page leaves `web_view` (its open dialogs close) and
// before `web_view`.
class PageDialogs : public web_modal::WebContentsModalDialogManagerDelegate,
                    public web_modal::WebContentsModalDialogHost {
 public:
  PageDialogs(content::WebContents* contents, views::WebView* web_view);
  PageDialogs(const PageDialogs&) = delete;
  PageDialogs& operator=(const PageDialogs&) = delete;
  ~PageDialogs() override;

  // A dialog is open over the page.
  bool IsOpen() const;

  // web_modal::WebContentsModalDialogManagerDelegate:
  void SetWebContentsBlocked(content::WebContents* web_contents,
                             bool blocked) override;
  web_modal::WebContentsModalDialogHost* GetWebContentsModalDialogHost(
      content::WebContents* web_contents) override;
  bool IsWebContentsVisible(content::WebContents* web_contents) override;

  // web_modal::WebContentsModalDialogHost:
  gfx::NativeView GetHostView() const override;
  gfx::Point GetDialogPosition(const gfx::Size& size) override;
  gfx::Size GetMaximumDialogSize() override;
  void AddObserver(web_modal::ModalDialogHostObserver* observer) override;
  void RemoveObserver(web_modal::ModalDialogHostObserver* observer) override;

 private:
  const base::WeakPtr<content::WebContents> contents_;
  const raw_ptr<views::WebView> web_view_;
  std::unique_ptr<ExternalProtocolObserver> clicks_;
  base::ObserverList<web_modal::ModalDialogHostObserver> observers_;
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_PAGE_DIALOGS_H_
