#ifndef BRO_RENDERER_ADBLOCK_COSMETIC_AGENT_H_
#define BRO_RENDERER_ADBLOCK_COSMETIC_AGENT_H_

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/memory/scoped_refptr.h"
#include "base/timer/timer.h"
#include "content/public/renderer/render_frame_observer.h"
#include "v8/include/v8-forward.h"

namespace bro::adblock {

class CosmeticRuleSet;

// What Chromium's subresource filter cannot do, in each frame where it is
// active (so the shield's per-site switch applies here too):
// - hide ad slots: a user style sheet with the domain's hiding rules, the
//   generic rules without a class or id, and the generic rules whose class or
//   id is in the page (looked up at DOMContentLoaded, load and twice after:
//   15 000 generic selectors, but a page only gets the few that can match);
// - run the domain's scriptlets (app/adblock/scriptlets.js) in the page's
//   main world as soon as it exists, before the page's scripts: YouTube's
//   video ads; and on every site, bro-cookies, which refuses cookie
//   banners.
//
// The rules are the lists' and the user's own (CosmeticRulesStore), the same
// from a document's start to its end.
//
// Owned by its RenderFrame.
class CosmeticAgent : public content::RenderFrameObserver {
 public:
  explicit CosmeticAgent(content::RenderFrame* render_frame);
  CosmeticAgent(const CosmeticAgent&) = delete;
  CosmeticAgent& operator=(const CosmeticAgent&) = delete;
  ~CosmeticAgent() override;

  // content::RenderFrameObserver:
  void DidCreateScriptContext(v8::Local<v8::Context> context,
                              int32_t world_id) override;
  void DidCreateDocumentElement() override;
  void DidDispatchDOMContentLoadedEvent() override;
  void DidFinishLoad() override;
  void OnDestruct() override;

 private:
  // The rules of the current document's site, if the filter is active there.
  struct DocumentRules {
    DocumentRules();
    DocumentRules(DocumentRules&&);
    ~DocumentRules();
    // What the views below point into.
    scoped_refptr<const CosmeticRuleSet> rules;
    uint32_t flags = 0;
    std::vector<std::string_view> hide;    // With the generic ones for all.
    std::vector<std::string_view> unhide;
    std::vector<std::string_view> scriptlets;
  };
  std::optional<DocumentRules> RulesForDocument() const;

  // Adds the generic rules for classes and ids not seen yet.
  void ScanPage();
  void Rescan();
  void RunScriptlets(v8::Local<v8::Context> context,
                     const std::vector<std::string_view>& scriptlets);
  // Hides `selectors` (except the domain's exceptions) with a user style
  // sheet: it beats the page's own !important rules.
  void Hide(const std::vector<std::string_view>& selectors);

  // Per document.
  bool active_ = false;
  bool generic_ = false;
  scoped_refptr<const CosmeticRuleSet> rules_;
  std::set<std::string_view> unhide_;  // Views into `rules_`.
  std::set<std::string> seen_keys_;
  int scans_left_ = 0;
  base::OneShotTimer rescan_timer_;
};

}  // namespace bro::adblock

#endif  // BRO_RENDERER_ADBLOCK_COSMETIC_AGENT_H_
