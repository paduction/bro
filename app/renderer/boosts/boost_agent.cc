#include "bro/renderer/boosts/boost_agent.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/time/time.h"
#include "base/values.h"
#include "content/public/common/isolated_world_ids.h"
#include "content/public/renderer/render_frame.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_registry.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "third_party/blink/public/mojom/css/preferred_color_scheme.mojom-shared.h"
#include "third_party/blink/public/mojom/script/script_evaluation_params.mojom-shared.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/web/web_css_origin.h"
#include "third_party/blink/public/web/web_frame_widget.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "third_party/blink/public/web/web_script_source.h"
#include "third_party/blink/public/web/web_settings.h"
#include "third_party/blink/public/web/web_view.h"

namespace bro::boosts {

BoostAgent::BoostAgent(content::RenderFrame* render_frame)
    : content::RenderFrameObserver(render_frame) {
  render_frame->GetAssociatedInterfaceRegistry()
      ->AddInterface<mojom::BoostAgent>(
          base::BindRepeating(&BoostAgent::Bind, base::Unretained(this)));
}

BoostAgent::~BoostAgent() = default;

void BoostAgent::Bind(
    mojo::PendingAssociatedReceiver<mojom::BoostAgent> receiver) {
  receivers_.Add(this, std::move(receiver));
}

void BoostAgent::OnDestruct() {
  delete this;
}

void BoostAgent::SetForNextDocument(mojom::DocumentBoostPtr boost) {
  next_ = std::move(boost);
}

void BoostAgent::DidCreateNewDocument() {
  boost_ = std::move(next_);
  inserted_css_.clear();
  sheet_ = blink::WebStyleSheetKey();
}

void BoostAgent::DidCreateDocumentElement() {
  if (boost_) {
    Apply();
  }
}

void BoostAgent::Update(mojom::DocumentBoostPtr boost) {
  boost_ = std::move(boost);
  Apply();
}

void BoostAgent::Apply() {
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  blink::WebDocument document = frame->GetDocument();
  if (document.IsNull()) {
    return;
  }
  // The same again (the browser repeats itself when the page's settings were
  // reset): no new style for nothing.
  if (boost_->css != inserted_css_) {
    if (!sheet_.IsNull()) {
      document.RemoveInsertedStyleSheet(sheet_, blink::WebCssOrigin::kUser);
      sheet_ = blink::WebStyleSheetKey();
    }
    if (!boost_->css.empty()) {
      sheet_ = document.InsertStyleSheet(
          blink::WebString::FromUtf8(boost_->css), nullptr,
          blink::WebCssOrigin::kUser);
    }
    inserted_css_ = boost_->css;
  }

  // Dark: the site's own dark theme if it has one, and what is still light
  // darkened by Blink, which leaves the pictures alone. Both are settings of
  // the whole page in this process; back to the browser's otherwise.
  blink::WebView* view = render_frame()->GetWebView();
  const blink::web_pref::WebPreferences& preferences =
      view->GetWebPreferences();
  blink::WebSettings* settings = view->GetSettings();
  settings->SetPreferredColorScheme(
      boost_->dark ? blink::mojom::PreferredColorScheme::kDark
                   : preferences.preferred_color_scheme);
  settings->SetForceDarkModeEnabled(boost_->dark ||
                                    preferences.force_dark_mode_enabled);

  // Of a frame and those under it. Null in a frame that has its parent's.
  if (blink::WebFrameWidget* widget = frame->FrameWidget()) {
    widget->SetTextZoomFactor(
        std::clamp(boost_->text_percent, 50u, 300u) / 100.f);
  }
}

void BoostAgent::RunZapScript(int32_t world_id,
                              const std::string& script,
                              RunZapScriptCallback callback) {
  if (world_id <= content::ISOLATED_WORLD_ID_GLOBAL ||
      world_id > content::ISOLATED_WORLD_ID_MAX) {
    std::move(callback).Run(std::nullopt);
    return;
  }
  const blink::WebScriptSource source(blink::WebString::FromUtf8(script));
  render_frame()->GetWebFrame()->RequestExecuteScript(
      world_id, base::span_from_ref(source),
      blink::mojom::UserActivationOption::kDoNotActivate,
      blink::mojom::EvaluationTiming::kAsynchronous,
      blink::mojom::LoadEventBlockingOption::kDoNotBlock,
      base::BindOnce(
          [](RunZapScriptCallback callback, std::optional<base::Value> value,
             base::TimeTicks) {
            std::move(callback).Run(
                value && value->is_string()
                    ? std::make_optional(value->GetString())
                    : std::nullopt);
          },
          std::move(callback)),
      blink::BackForwardCacheAware::kAllow,
      blink::mojom::WantResultOption::kWantResult,
      blink::mojom::PromiseResultOption::kAwait, blink::WebString());
}

}  // namespace bro::boosts
