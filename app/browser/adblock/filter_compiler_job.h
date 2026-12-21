#ifndef BRO_BROWSER_ADBLOCK_FILTER_COMPILER_JOB_H_
#define BRO_BROWSER_ADBLOCK_FILTER_COMPILER_JOB_H_

#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "base/timer/timer.h"
#include "bro/adblock/mojom/adblock.mojom.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace bro::adblock {

// One compilation in a utility process of its own, which ends with it.
// `done` gets the rules, or null if the process crashed or took too long; it
// may delete the job. Deleted before, the job is given up.
class FilterCompilerJob {
 public:
  using Done = base::OnceCallback<void(mojom::CompiledRulesPtr)>;

  FilterCompilerJob(std::vector<mojom::FilterListPtr> lists, Done done);
  FilterCompilerJob(std::string_view user_filters, Done done);
  FilterCompilerJob(const FilterCompilerJob&) = delete;
  FilterCompilerJob& operator=(const FilterCompilerJob&) = delete;
  ~FilterCompilerJob();

 private:
  explicit FilterCompilerJob(Done done);
  void Finish(mojom::CompiledRulesPtr rules);

  mojo::Remote<mojom::FilterCompiler> service_;
  base::OneShotTimer timeout_;
  Done done_;
};

}  // namespace bro::adblock

#endif  // BRO_BROWSER_ADBLOCK_FILTER_COMPILER_JOB_H_
