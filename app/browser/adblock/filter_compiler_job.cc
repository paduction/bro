#include "bro/browser/adblock/filter_compiler_job.h"

#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/time/time.h"
#include "content/public/browser/service_process_host.h"
#include "mojo/public/cpp/base/big_buffer.h"

namespace bro::adblock {

namespace {

// A second or two is enough for the lists.
constexpr base::TimeDelta kTimeout = base::Minutes(2);

}  // namespace

// The callbacks are Unretained: `service_` and `timeout_` run none once
// deleted.
FilterCompilerJob::FilterCompilerJob(Done done)
    : service_(content::ServiceProcessHost::Launch<mojom::FilterCompiler>(
          content::ServiceProcessHost::Options()
              .WithDisplayName(u"Bro: ad blocker lists")
              .Pass())),
      done_(std::move(done)) {
  service_.set_disconnect_handler(
      base::BindOnce(&FilterCompilerJob::Finish, base::Unretained(this),
                     mojom::CompiledRulesPtr()));
  timeout_.Start(FROM_HERE, kTimeout,
                 base::BindOnce(&FilterCompilerJob::Finish,
                                base::Unretained(this),
                                mojom::CompiledRulesPtr()));
}

FilterCompilerJob::FilterCompilerJob(std::vector<mojom::FilterListPtr> lists,
                                     Done done)
    : FilterCompilerJob(std::move(done)) {
  service_->CompileLists(std::move(lists),
                         base::BindOnce(&FilterCompilerJob::Finish,
                                        base::Unretained(this)));
}

FilterCompilerJob::FilterCompilerJob(std::string_view user_filters, Done done)
    : FilterCompilerJob(std::move(done)) {
  service_->CompileUserFilters(
      mojo_base::BigBuffer(base::as_byte_span(user_filters)),
      base::BindOnce(&FilterCompilerJob::Finish, base::Unretained(this)));
}

FilterCompilerJob::~FilterCompilerJob() = default;

void FilterCompilerJob::Finish(mojom::CompiledRulesPtr rules) {
  service_.reset();
  timeout_.Stop();
  std::move(done_).Run(std::move(rules));
  // `this` may be deleted.
}

}  // namespace bro::adblock
