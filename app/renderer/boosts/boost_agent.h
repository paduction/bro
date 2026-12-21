#ifndef BRO_RENDERER_BOOSTS_BOOST_AGENT_H_
#define BRO_RENDERER_BOOSTS_BOOST_AGENT_H_

#include <cstdint>
#include <string>

#include "bro/boosts/mojom/boosts.mojom.h"
#include "content/public/renderer/render_frame_observer.h"
#include "mojo/public/cpp/bindings/associated_receiver_set.h"
#include "mojo/public/cpp/bindings/pending_associated_receiver.h"
#include "third_party/blink/public/web/web_document.h"

namespace bro::boosts {

// Applies a site's Boost (//bro/browser/boosts) in a frame, as told by the
// browser just before the document commits: its style sheet goes in with the
// document's first element, before anything is painted. It is a user style
// sheet: the page's scripts do not find it in document.styleSheets, and it
// beats the page's own !important rules.
//
// A frame the browser says nothing to (any site without a Boost) costs
// nothing. Owned by its RenderFrame.
class BoostAgent : public content::RenderFrameObserver,
                   public mojom::BoostAgent {
 public:
  explicit BoostAgent(content::RenderFrame* render_frame);
  BoostAgent(const BoostAgent&) = delete;
  BoostAgent& operator=(const BoostAgent&) = delete;
  ~BoostAgent() override;

  // content::RenderFrameObserver:
  void DidCreateNewDocument() override;
  void DidCreateDocumentElement() override;
  void OnDestruct() override;

  // mojom::BoostAgent:
  void SetForNextDocument(mojom::DocumentBoostPtr boost) override;
  void Update(mojom::DocumentBoostPtr boost) override;
  void RunZapScript(int32_t world_id,
                    const std::string& script,
                    RunZapScriptCallback callback) override;

 private:
  void Bind(mojo::PendingAssociatedReceiver<mojom::BoostAgent> receiver);
  void Apply();

  mojom::DocumentBoostPtr next_;
  // The current document's, if it has one; its style sheet, once inserted.
  mojom::DocumentBoostPtr boost_;
  std::string inserted_css_;
  blink::WebStyleSheetKey sheet_;

  mojo::AssociatedReceiverSet<mojom::BoostAgent> receivers_;
};

}  // namespace bro::boosts

#endif  // BRO_RENDERER_BOOSTS_BOOST_AGENT_H_
