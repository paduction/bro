#include "bro/renderer/adblock/cosmetic_rules_store.h"

#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "bro/adblock/grit/bro_adblock_resources.h"
#include "content/public/renderer/render_thread.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_registry.h"
#include "ui/base/resource/resource_bundle.h"

namespace bro::adblock {

namespace {

// The rules shipped in the app, or null if absent or damaged.
const CosmeticRules* BundledRules() {
  // Never deleted: the resource pack outlives the renderer's work.
  static const CosmeticRules* const rules =
      new CosmeticRules(base::as_byte_span(
          ui::ResourceBundle::GetSharedInstance().GetRawDataResource(
              IDR_BRO_ADBLOCK_COSMETIC_RULES)));
  return rules->IsValid() ? rules : nullptr;
}

// The rules of `region`, its memory mapped in `memory`.
std::optional<CosmeticRules> Map(const base::ReadOnlySharedMemoryRegion& region,
                                 base::ReadOnlySharedMemoryMapping& memory) {
  if (!region.IsValid()) {
    return std::nullopt;
  }
  memory = region.Map();
  if (!memory.IsValid()) {
    return std::nullopt;
  }
  std::optional<CosmeticRules> rules(std::in_place,
                                     memory.GetMemoryAsSpan<uint8_t>());
  if (!rules->IsValid()) {
    rules.reset();
  }
  return rules;
}

}  // namespace

CosmeticRuleSet::CosmeticRuleSet(const base::ReadOnlySharedMemoryRegion& lists,
                                 const base::ReadOnlySharedMemoryRegion& user)
    : lists_(Map(lists, lists_memory_)), user_(Map(user, user_memory_)) {}

CosmeticRuleSet::~CosmeticRuleSet() = default;

const CosmeticRules* CosmeticRuleSet::lists() const {
  return lists_ ? &*lists_ : BundledRules();
}

const CosmeticRules* CosmeticRuleSet::user() const {
  return user_ ? &*user_ : nullptr;
}

CosmeticRulesStore::CosmeticRulesStore()
    : rules_(base::MakeRefCounted<CosmeticRuleSet>(
          base::ReadOnlySharedMemoryRegion(),
          base::ReadOnlySharedMemoryRegion())) {}

CosmeticRulesStore::~CosmeticRulesStore() = default;

// static
CosmeticRulesStore& CosmeticRulesStore::Get() {
  static base::NoDestructor<CosmeticRulesStore> store;
  return *store;
}

// static
void CosmeticRulesStore::Create(content::RenderThread* thread) {
  thread->AddObserver(&Get());
}

// static
scoped_refptr<const CosmeticRuleSet> CosmeticRulesStore::Current() {
  return Get().rules_;
}

void CosmeticRulesStore::RegisterMojoInterfaces(
    blink::AssociatedInterfaceRegistry* associated_interfaces) {
  // Unretained: never deleted.
  associated_interfaces->AddInterface<mojom::CosmeticRulesReceiver>(
      base::BindRepeating(&CosmeticRulesStore::Bind, base::Unretained(this)));
}

void CosmeticRulesStore::UnregisterMojoInterfaces(
    blink::AssociatedInterfaceRegistry* associated_interfaces) {
  associated_interfaces->RemoveInterface(mojom::CosmeticRulesReceiver::Name_);
}

void CosmeticRulesStore::Bind(
    mojo::PendingAssociatedReceiver<mojom::CosmeticRulesReceiver> receiver) {
  // One per message: the browser keeps no remote.
  receiver_.reset();
  receiver_.Bind(std::move(receiver));
}

void CosmeticRulesStore::SetCosmeticRules(
    base::ReadOnlySharedMemoryRegion lists,
    base::ReadOnlySharedMemoryRegion user) {
  rules_ = base::MakeRefCounted<CosmeticRuleSet>(lists, user);
}

}  // namespace bro::adblock
