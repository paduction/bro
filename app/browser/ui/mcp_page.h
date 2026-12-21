#ifndef BRO_BROWSER_UI_MCP_PAGE_H_
#define BRO_BROWSER_UI_MCP_PAGE_H_

#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "bro/browser/ui/mcp_page_text.h"
#include "content/public/browser/devtools_agent_host_client.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/gfx/geometry/size.h"
#include "url/gurl.h"

namespace content {
class DevToolsAgentHost;
class WebContents;
}  // namespace content

// A page an AI assistant acts in (mcp_control.h): looks at it, clicks,
// types, scrolls, goes elsewhere. Through Chromium's own DevTools agent,
// from inside the browser (no port, no infobar), and never elsewhere than in
// a web page (http, https); what its console and its network say is kept
// from its first use on. Passwords, one-time codes and payment cards are
// neither read, shown nor typed, and only the user answers dialogs and picks
// files.
namespace bro::mcp {

// MCP content of one text.
base::ListValue TextContent(std::string text);

// `text` from the web as MCP text: after `about`, marked as data.
std::string FromTheWeb(std::string_view about, std::string_view text);

// A page (`url`) an assistant may act in: not Bro's own, an extension's or a
// file.
bool IsWebUrl(const GURL& url);

// Whether an assistant acts in the page now: it isn't put to sleep.
bool IsPageDriven(const content::WebContents* contents);

class PageDriver : public content::DevToolsAgentHostClient,
                   public content::WebContentsObserver {
 public:
  // MCP content, and whether the tool failed.
  using Done = base::OnceCallback<void(base::ListValue content, bool error)>;

  explicit PageDriver(content::WebContents* contents);
  PageDriver(const PageDriver&) = delete;
  PageDriver& operator=(const PageDriver&) = delete;
  ~PageDriver() override;

  // Whether `name` is one of its tools.
  static bool HasTool(std::string_view name);

  // Runs tool `name`, one at a time; `done` runs once, later.
  void Run(const std::string& name,
           const base::DictValue& arguments,
           Done done);
  // Gives up the running tool, which answers `why`.
  void Cancel(const std::string& why);

 private:
  // A DevTools command's answer, none when it failed.
  using Reply = base::OnceCallback<void(std::optional<base::DictValue>)>;
  using Then = base::OnceCallback<void(base::DictValue)>;
  struct Tool;
  static base::span<const Tool> PageTools();

  struct ConsoleLine {
    std::string level;
    std::string text;
    std::string source;
  };
  struct Request {
    std::string line;
    bool failed = false;
  };
  // A frame to snapshot (DevTools' id).
  struct Frame {
    std::string id;
    bool main = false;
  };

  // MARK: The tools.
  void Snapshot();
  void Click();
  void Hover();
  void TypeText();
  void FillField();
  void SelectOption();
  void PressKey();
  void ScrollPage();
  void Navigate();
  void GoBack();
  void GoForward();
  void Reload();
  void WaitFor();
  void TakeScreenshot();
  void ReadConsole();
  void ReadNetwork();

  void Start(const Tool& tool);
  // The tab's first page is there: runs the tool that waits for it.
  void OnFirstPage();

  // Their steps.
  void OnFrameTree(base::DictValue result);
  void NextFrame();
  void OnFrameNodes(Frame frame, int owner, base::DictValue result);
  void NextField();
  void FinishSnapshot();
  void StartTyping();
  void TypeNext();
  void OnFillField(int node, base::DictValue field);
  void OnFillFocused(int node, base::DictValue focused);
  void CheckFilled(int node);
  void PressNext(const KeyPress& press, int left);
  void Press(const KeyPress& press, base::OnceClosure then);
  void PollWait();
  void OnWaitText(bool wanted, base::Value found);
  void PollSettled();
  using FrameAnswer = std::pair<content::WeakDocumentPtr, base::Value>;
  void OnFields(std::vector<FrameAnswer> answers);
  void OnMasked(std::vector<FrameAnswer> answers);
  void OnDrawn(std::vector<bool> drawn);
  void OnCopied(gfx::Size output, const content::CopyFromSurfaceResult& result);
  void OnEncoded(gfx::Size size, std::string base64);
  void Unmask();

  // MARK: Parts.

  // Runs `then` with the page point `ref`, or x and y in the last picture,
  // stands for: {x, y, kind}. Fails the tool when it can't be clicked.
  void FindPoint(Then then);
  void OnPoint(Then then, base::DictValue point);
  void CheckFrameAt(Then then, base::DictValue point);
  // Runs `then` if text may be typed where the focus is: not in a secret
  // field, nor out of the web. `any_field`: a key that leaves a field as it
  // is, fine in a secret one.
  void CheckFocus(bool any_field, base::OnceClosure then);
  void OnFocused(bool any_field, base::OnceClosure then, base::Value focused);
  // Operation `op` of the page script (mcp_page_script.h) on the node `ref`
  // of the last snapshot, or on the page without one.
  void RunScript(std::optional<int> node,
                 const char* op,
                 base::Value argument,
                 Then then);
  void OnWorld(std::optional<int> node,
               const char* op,
               base::Value argument,
               Then then,
               base::DictValue result);
  void CallScript(base::DictValue params,
                  const char* op,
                  base::Value argument,
                  Then then);
  // The reference in the tool's arguments; fails the tool when it is wrong,
  // or missing and `needed`.
  bool ReadRef(bool needed, std::optional<int>& node);
  // Whether an assistant may type in `field` (the page script's "field");
  // fails the tool otherwise.
  bool MayFill(const base::DictValue& field);
  // Waits for the page to settle, then answers `text` and where it is.
  void Settle(std::string text, base::TimeDelta limit);
  std::string WhereNow();

  void Succeed(std::string text);
  void Fail(std::string text);
  void Finish(base::ListValue content, bool error);

  // MARK: DevTools.
  bool Attach();
  void Detach();
  void OnIdle();
  void Send(std::string_view method, base::DictValue params, Reply reply);
  // As Send(); the tool fails with `otherwise` when the command does.
  void Call(std::string_view method,
            base::DictValue params,
            Then then,
            const char* otherwise = nullptr);
  void OnEvent(std::string_view method, const base::DictValue& params);

  // content::DevToolsAgentHostClient:
  void DispatchProtocolMessage(content::DevToolsAgentHost* host,
                               base::span<const uint8_t> message) override;
  void AgentHostClosed(content::DevToolsAgentHost* host) override;
  bool MayAttachToURL(const GURL& url, bool is_webui) override;
  bool MayAttachToRenderFrameHost(content::RenderFrameHost* frame) override;
  bool IsTrusted() override;
  bool MayReadLocalFiles() override;
  bool MayWriteLocalFiles() override;
  std::string GetTypeForMetrics() override;

  // content::WebContentsObserver:
  void DOMContentLoaded(content::RenderFrameHost* render_frame_host) override;
  void DidStopLoading() override;
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void OnDidAddMessageToConsole(
      content::RenderFrameHost* source_frame,
      blink::mojom::ConsoleMessageLevel log_level,
      const std::u16string& message,
      int32_t line_no,
      const std::u16string& source_id,
      const std::optional<std::u16string>& untrusted_stack_trace) override;
  void ResourceLoadComplete(
      content::RenderFrameHost* render_frame_host,
      const content::GlobalRequestID& request_id,
      const GURL& original_url,
      const blink::mojom::ResourceLoadInfo& resource_load_info) override;
  void DidOpenRequestedURL(content::WebContents* new_contents,
                           content::RenderFrameHost* source_render_frame_host,
                           const GURL& url,
                           const content::Referrer& referrer,
                           WindowOpenDisposition disposition,
                           ui::PageTransition transition,
                           bool started_from_context_menu,
                           bool renderer_initiated) override;
  void WebContentsDestroyed() override;

  // MARK: The running tool.
  Done done_;
  base::DictValue arguments_;
  // Its name, while it waits for the tab's first page.
  std::string waiting_tool_;
  base::OneShotTimer timeout_;
  base::RepeatingTimer poll_;
  base::TimeTicks poll_until_;
  std::string settle_text_;
  // The document it began in.
  int started_in_ = 0;
  // Snapshot: the nodes so far, the frames and fields left to ask.
  base::ListValue nodes_;
  std::deque<Frame> frames_left_;
  int frame_index_ = 0;
  std::deque<std::pair<int, std::string>> fields_left_;
  std::map<int, Secret> secrets_;
  // Typing: what is left, a character at a time (a long text at once).
  std::deque<std::string> typing_;
  // Picture: the frames' fields to hide, whether some are hidden.
  using MaskedFrame = std::pair<content::WeakDocumentPtr, std::vector<int>>;
  std::vector<MaskedFrame> masks_;
  bool masked_ = false;
  double page_width_ = 0;
  std::vector<base::WeakPtr<content::WebContents>> opened_;
  bool wants_file_ = false;

  // MARK: The page.
  // Counts its documents, from 1 (the references').
  int document_ = 1;
  // Why the last one didn't load, if it didn't.
  std::string load_error_;
  // The inner frame of the last snapshots' nodes (DevTools' ids); the main
  // frame's are left out.
  std::map<int, std::string> frame_of_;
  // CSS pixels for one pixel of the last picture; 0 without one.
  double picture_scale_ = 0;
  // The dialog the page shows, if any.
  std::optional<std::string> dialog_;
  std::deque<ConsoleLine> console_;
  std::deque<Request> requests_;

  scoped_refptr<content::DevToolsAgentHost> host_;
  int next_id_ = 1;
  std::map<int, Reply> replies_;
  // Lists open in the page, not as a Mac menu, which would wait for the user.
  base::ScopedClosureRunner page_menus_;
  base::OneShotTimer idle_;

  base::WeakPtrFactory<PageDriver> weak_factory_{this};
  // The running tool's.
  base::WeakPtrFactory<PageDriver> tool_factory_{this};
};

}  // namespace bro::mcp

#endif  // BRO_BROWSER_UI_MCP_PAGE_H_
