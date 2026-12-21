#include "bro/renderer/webkit/protected_media_agent.h"

#include <string_view>
#include <tuple>

#include "base/time/time.h"
#include "bro/renderer/webkit/refusal_message.h"
#include "content/public/common/isolated_world_ids.h"
#include "content/public/renderer/render_frame.h"
#include "third_party/blink/public/mojom/devtools/console_message.mojom-shared.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/web/web_console_message.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "v8/include/v8-context.h"
#include "v8/include/v8-exception.h"
#include "v8/include/v8-function-callback.h"
#include "v8/include/v8-function.h"
#include "v8/include/v8-isolate.h"
#include "v8/include/v8-local-handle.h"
#include "v8/include/v8-microtask-queue.h"
#include "v8/include/v8-object.h"
#include "v8/include/v8-primitive.h"

namespace bro::webkit {

namespace {

constexpr char kMethod[] = "requestMediaKeySystemAccess";
constexpr std::string_view kWidevine = "com.widevine.alpha";
// Long enough for Chromium to answer, and for a page that asks for several
// configurations in a row to be told of once.
constexpr base::TimeDelta kAnswerDelay = base::Seconds(1);

v8::Local<v8::String> Text(v8::Isolate* isolate, const char* text) {
  return v8::String::NewFromUtf8(isolate, text,
                                 v8::NewStringType::kInternalized)
      .ToLocalChecked();
}

bool IsWidevine(v8::Isolate* isolate, v8::Local<v8::Value> key_system) {
  if (!key_system->IsString()) {
    return false;
  }
  // With its variants ("com.widevine.alpha.experiment").
  const v8::String::Utf8Value name(isolate, key_system);
  return *name && std::string_view(*name, name.length()).starts_with(kWidevine);
}

}  // namespace

ProtectedMediaAgent::ProtectedMediaAgent(content::RenderFrame* render_frame)
    : content::RenderFrameObserver(render_frame),
      content::RenderFrameObserverTracker<ProtectedMediaAgent>(render_frame) {}

ProtectedMediaAgent::~ProtectedMediaAgent() = default;

void ProtectedMediaAgent::DidCreateScriptContext(
    v8::Local<v8::Context> context,
    int32_t world_id) {
  if (world_id != content::ISOLATED_WORLD_ID_GLOBAL) {
    return;
  }
  v8::Isolate* isolate = v8::Isolate::GetCurrent();
  v8::HandleScope handle_scope(isolate);
  v8::Context::Scope context_scope(context);
  v8::MicrotasksScope microtasks(context,
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::TryCatch try_catch(isolate);  // Never into the page.
  // Absent from a page that isn't secure, which has no protected media.
  const v8::Local<v8::String> method = Text(isolate, kMethod);
  v8::Local<v8::Value> navigator;
  v8::Local<v8::Value> prototype;
  v8::Local<v8::Value> original;
  if (!context->Global()
           ->Get(context, Text(isolate, "navigator"))
           .ToLocal(&navigator) ||
      !navigator->IsObject()) {
    return;
  }
  prototype = navigator.As<v8::Object>()->GetPrototype();
  if (!prototype->IsObject() ||
      !prototype.As<v8::Object>()->Get(context, method).ToLocal(&original) ||
      !original->IsFunction()) {
    return;
  }
  // A native function too, with the same name and number of arguments: the
  // pages that check see nothing else. It holds the original itself.
  v8::Local<v8::Function> replacement;
  if (!v8::Function::New(context, &ProtectedMediaAgent::OnRequest, original,
                         /*length=*/2, v8::ConstructorBehavior::kThrow)
           .ToLocal(&replacement)) {
    return;
  }
  replacement->SetName(method);
  std::ignore = prototype.As<v8::Object>()->Set(context, method, replacement);
}

void ProtectedMediaAgent::WillReleaseScriptContext(
    v8::Local<v8::Context> context,
    int32_t world_id) {
  if (world_id == content::ISOLATED_WORLD_ID_GLOBAL) {
    timer_.Stop();
    answer_.Reset();
  }
}

void ProtectedMediaAgent::OnDestruct() {
  delete this;
}

// static
void ProtectedMediaAgent::OnRequest(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* isolate = info.GetIsolate();
  v8::Local<v8::Context> context = isolate->GetCurrentContext();
  v8::LocalVector<v8::Value> arguments(isolate);
  for (int i = 0; i < info.Length(); ++i) {
    arguments.push_back(info[i]);
  }
  v8::Local<v8::Value> answer;
  if (!info.DataV2()
           .As<v8::Value>()
           .As<v8::Function>()
           ->Call(context, info.This(), static_cast<int>(arguments.size()),
                  arguments.data())
           .ToLocal(&answer)) {
    return;  // What it threw goes to the page.
  }
  info.GetReturnValue().Set(answer);
  if (info.Length() < 1 || !answer->IsPromise() ||
      !IsWidevine(isolate, info[0])) {
    return;
  }
  blink::WebLocalFrame* frame = blink::WebLocalFrame::FrameForContext(context);
  content::RenderFrame* render_frame =
      frame ? content::RenderFrame::FromWebFrame(frame) : nullptr;
  if (ProtectedMediaAgent* agent =
          render_frame ? ProtectedMediaAgent::Get(render_frame) : nullptr) {
    agent->Watch(isolate, answer.As<v8::Promise>());
  }
}

void ProtectedMediaAgent::Watch(v8::Isolate* isolate,
                                v8::Local<v8::Promise> answer) {
  // Only its state is read, later: a handler added here would hide from the
  // page that it left a refusal without one.
  answer_.Reset(isolate, answer);
  clicked_ |= render_frame()->GetWebFrame()->HasTransientUserActivation();
  if (!timer_.IsRunning()) {
    timer_.Start(FROM_HERE, kAnswerDelay, this, &ProtectedMediaAgent::Check);
  }
}

void ProtectedMediaAgent::Check() {
  v8::Isolate* isolate = v8::Isolate::GetCurrent();
  v8::HandleScope handle_scope(isolate);
  const bool refused =
      !answer_.IsEmpty() &&
      answer_.Get(isolate)->State() == v8::Promise::kRejected;
  const bool clicked = clicked_;
  answer_.Reset();
  clicked_ = false;
  if (refused) {
    render_frame()->GetWebFrame()->AddMessageToConsole(blink::WebConsoleMessage(
        blink::mojom::ConsoleMessageLevel::kVerbose,
        blink::WebString::FromUtf8(clicked ? kRefusedAfterClickMessage
                                           : kRefusedMessage)));
  }
}

}  // namespace bro::webkit
