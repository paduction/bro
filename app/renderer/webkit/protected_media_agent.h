#ifndef BRO_RENDERER_WEBKIT_PROTECTED_MEDIA_AGENT_H_
#define BRO_RENDERER_WEBKIT_PROTECTED_MEDIA_AGENT_H_

#include <cstdint>

#include "base/timer/timer.h"
#include "content/public/renderer/render_frame_observer.h"
#include "content/public/renderer/render_frame_observer_tracker.h"
#include "v8/include/v8-forward.h"
#include "v8/include/v8-persistent-handle.h"
#include "v8/include/v8-promise.h"

namespace bro::webkit {

// Tells the browser when a page asks for Widevine, which Bro doesn't have,
// and is refused (refusal_message.h): navigator.requestMediaKeySystemAccess()
// goes through this, in the page's world, and answers the page as before.
// Nothing runs in a page that doesn't call it.
//
// Owned by its RenderFrame.
class ProtectedMediaAgent
    : public content::RenderFrameObserver,
      public content::RenderFrameObserverTracker<ProtectedMediaAgent> {
 public:
  explicit ProtectedMediaAgent(content::RenderFrame* render_frame);
  ProtectedMediaAgent(const ProtectedMediaAgent&) = delete;
  ProtectedMediaAgent& operator=(const ProtectedMediaAgent&) = delete;
  ~ProtectedMediaAgent() override;

  // content::RenderFrameObserver:
  void DidCreateScriptContext(v8::Local<v8::Context> context,
                              int32_t world_id) override;
  void WillReleaseScriptContext(v8::Local<v8::Context> context,
                                int32_t world_id) override;
  void OnDestruct() override;

 private:
  static void OnRequest(const v8::FunctionCallbackInfo<v8::Value>& info);
  // The page was given `answer`: looked at in a moment.
  void Watch(v8::Isolate* isolate, v8::Local<v8::Promise> answer);
  void Check();

  // The last answer, and whether it came after a click.
  v8::Global<v8::Promise> answer_;
  bool clicked_ = false;
  base::OneShotTimer timer_;
};

}  // namespace bro::webkit

#endif  // BRO_RENDERER_WEBKIT_PROTECTED_MEDIA_AGENT_H_
