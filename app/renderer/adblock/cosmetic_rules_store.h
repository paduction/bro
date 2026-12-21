#ifndef BRO_RENDERER_ADBLOCK_COSMETIC_RULES_STORE_H_
#define BRO_RENDERER_ADBLOCK_COSMETIC_RULES_STORE_H_

#include <optional>

#include "base/memory/read_only_shared_memory_region.h"
#include "base/memory/ref_counted.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/shared_memory_mapping.h"
#include "base/no_destructor.h"
#include "bro/adblock/cosmetic_rules.h"
#include "bro/adblock/mojom/adblock.mojom.h"
#include "content/public/renderer/render_thread_observer.h"
#include "mojo/public/cpp/bindings/associated_receiver.h"
#include "mojo/public/cpp/bindings/pending_associated_receiver.h"

namespace content {
class RenderThread;
}

namespace bro::adblock {

// The cosmetic rules of a document: the lists' (shipped in the app, or
// downloaded by the browser) and the user's own. A document holds those it
// started with, whose memory stays mapped as long as it does.
class CosmeticRuleSet : public base::RefCounted<CosmeticRuleSet> {
 public:
  // Takes memory shared by the browser; the app's rules stand in for `lists`
  // if it is absent or damaged.
  CosmeticRuleSet(const base::ReadOnlySharedMemoryRegion& lists,
                  const base::ReadOnlySharedMemoryRegion& user);
  CosmeticRuleSet(const CosmeticRuleSet&) = delete;
  CosmeticRuleSet& operator=(const CosmeticRuleSet&) = delete;

  // Null if absent.
  const CosmeticRules* lists() const;
  const CosmeticRules* user() const;

 private:
  friend class base::RefCounted<CosmeticRuleSet>;
  ~CosmeticRuleSet();

  base::ReadOnlySharedMemoryMapping lists_memory_;
  base::ReadOnlySharedMemoryMapping user_memory_;
  std::optional<CosmeticRules> lists_;
  std::optional<CosmeticRules> user_;
};

// Receives the rules from the browser, one per renderer, on its main thread.
class CosmeticRulesStore : public content::RenderThreadObserver,
                           public mojom::CosmeticRulesReceiver {
 public:
  // Called when the render thread starts: the browser sends the rules before
  // the first page.
  static void Create(content::RenderThread* thread);
  // Those for the documents that start now.
  static scoped_refptr<const CosmeticRuleSet> Current();

  CosmeticRulesStore(const CosmeticRulesStore&) = delete;
  CosmeticRulesStore& operator=(const CosmeticRulesStore&) = delete;

 private:
  friend class base::NoDestructor<CosmeticRulesStore>;
  CosmeticRulesStore();
  ~CosmeticRulesStore() override;
  static CosmeticRulesStore& Get();

  // content::RenderThreadObserver:
  void RegisterMojoInterfaces(
      blink::AssociatedInterfaceRegistry* associated_interfaces) override;
  void UnregisterMojoInterfaces(
      blink::AssociatedInterfaceRegistry* associated_interfaces) override;

  // mojom::CosmeticRulesReceiver:
  void SetCosmeticRules(base::ReadOnlySharedMemoryRegion lists,
                        base::ReadOnlySharedMemoryRegion user) override;

  void Bind(
      mojo::PendingAssociatedReceiver<mojom::CosmeticRulesReceiver> receiver);

  scoped_refptr<const CosmeticRuleSet> rules_;
  mojo::AssociatedReceiver<mojom::CosmeticRulesReceiver> receiver_{this};
};

}  // namespace bro::adblock

#endif  // BRO_RENDERER_ADBLOCK_COSMETIC_RULES_STORE_H_
