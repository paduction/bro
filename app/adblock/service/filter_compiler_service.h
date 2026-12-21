#ifndef BRO_ADBLOCK_SERVICE_FILTER_COMPILER_SERVICE_H_
#define BRO_ADBLOCK_SERVICE_FILTER_COMPILER_SERVICE_H_

#include <vector>

#include "bro/adblock/mojom/adblock.mojom.h"
#include "mojo/public/cpp/base/big_buffer.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"

namespace bro::adblock {

// The utility process that compiles filter lists (filter_compiler.h),
// started by the browser for one job (chrome/utility/services.cc).
class FilterCompilerService : public mojom::FilterCompiler {
 public:
  explicit FilterCompilerService(
      mojo::PendingReceiver<mojom::FilterCompiler> receiver);
  FilterCompilerService(const FilterCompilerService&) = delete;
  FilterCompilerService& operator=(const FilterCompilerService&) = delete;
  ~FilterCompilerService() override;

  // mojom::FilterCompiler:
  void CompileLists(std::vector<mojom::FilterListPtr> lists,
                    CompileListsCallback callback) override;
  void CompileUserFilters(mojo_base::BigBuffer text,
                          CompileUserFiltersCallback callback) override;

 private:
  mojo::Receiver<mojom::FilterCompiler> receiver_;
};

}  // namespace bro::adblock

#endif  // BRO_ADBLOCK_SERVICE_FILTER_COMPILER_SERVICE_H_
