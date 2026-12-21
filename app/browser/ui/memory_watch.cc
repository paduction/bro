#include "bro/browser/ui/memory_watch.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "base/allocator/partition_allocator/src/partition_alloc/memory_reclaimer.h"
#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/system/sys_info.h"
#include "build/build_config.h"
#include "components/performance_manager/public/resource_attribution/queries.h"
#include "components/performance_manager/public/resource_attribution/resource_types.h"
#include "content/public/browser/web_contents.h"

#if BUILDFLAG(IS_MAC)
#include <mach/mach.h>
#include <malloc/malloc.h>
#endif

namespace bro {

namespace {

using resource_attribution::PageContext;

// --bro-memory-test=SECONDS[,MB] (tests): checks every SECONDS, a page is
// heavy from MB, and busy from 1 % of a processor.
std::pair<int, int> TestValues() {
  static const std::pair<int, int> values = [] {
    std::pair<int, int> result;
    const std::string text =
        base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
            "bro-memory-test");
    const size_t comma = text.find(',');
    base::StringToInt(text.substr(0, comma), &result.first);
    if (comma != std::string::npos) {
      base::StringToInt(text.substr(comma + 1), &result.second);
    }
    return result;
  }();
  return values;
}

}  // namespace

// static
int64_t MemoryWatch::HeavyPageBytes() {
  if (TestValues().second > 0) {
    return int64_t{TestValues().second} << 20;
  }
  return std::clamp<int64_t>(
      base::SysInfo::AmountOfTotalPhysicalMemory().InBytes() / 8,
      int64_t{2} << 30, int64_t{6} << 30);
}

// static
MemoryWatch& MemoryWatch::Get() {
  static base::NoDestructor<MemoryWatch> watch;
  return *watch;
}

MemoryWatch::MemoryWatch()
    : give_back_timer_(FROM_HERE,
                       TestValues().first > 0 ? base::Seconds(2)
                                              : base::Seconds(20),
                       base::BindRepeating(&MemoryWatch::GiveMemoryBack,
                                           base::Unretained(this))),
      pressure_registration_(
          FROM_HERE,
          base::MemoryPressureListenerTag::kMemoryPressureListenerPolicy,
          this) {
  cpu_timer_.Start(FROM_HERE,
                   TestValues().first > 0 ? base::Seconds(TestValues().first)
                                          : base::Minutes(1),
                   base::BindRepeating(&MemoryWatch::CheckCpu,
                                       base::Unretained(this)));
  if (auto* collector = TabResourceUsageCollector::Get()) {
    memory_observation_.Observe(collector);
  }
}

MemoryWatch::~MemoryWatch() = default;

void MemoryWatch::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void MemoryWatch::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

void MemoryWatch::TabsClosed() {
  // Once after the last of several.
  give_back_timer_.Reset();
}

void MemoryWatch::OnMemoryPressure(base::MemoryPressureLevel level) {
  if (level == base::MEMORY_PRESSURE_LEVEL_NONE) {
    return;
  }
  for (Observer& observer : observers_) {
    observer.OnMemoryShort(level == base::MEMORY_PRESSURE_LEVEL_CRITICAL);
  }
  TabsClosed();
}

void MemoryWatch::OnTabResourceMetricsRefreshed() {
  for (Observer& observer : observers_) {
    observer.OnPagesMeasured();
  }
}

void MemoryWatch::CheckCpu() {
  resource_attribution::QueryBuilder()
      .AddAllContextsOfType<PageContext>()
      .AddResourceType(resource_attribution::ResourceType::kCPUTime)
      .QueryOnce(base::BindOnce(&MemoryWatch::OnCpu,
                                weak_factory_.GetWeakPtr()));
}

void MemoryWatch::OnCpu(const resource_attribution::QueryResultMap& results) {
  std::map<PageContext, Page> pages;
  std::vector<base::WeakPtr<content::WebContents>> runaways;
  for (const auto& [context, result] : results) {
    const auto* page = std::get_if<PageContext>(&context);
    if (!page || !result.cpu_time_result) {
      continue;
    }
    Page now{.cpu = result.cpu_time_result->cumulative_cpu,
             .time = result.cpu_time_result->metadata.measurement_time};
    if (auto it = pages_.find(*page);
        it != pages_.end() && now.time > it->second.time) {
      const double share =
          100.0 * (now.cpu - it->second.cpu) / (now.time - it->second.time);
      now.busy_checks =
          share >= (TestValues().first > 0 ? 1 : kRunawayCpu) ? it->second.busy_checks + 1 : 0;
      if (content::WebContents* contents = page->GetWebContents();
          contents && now.busy_checks >= kRunawayChecks) {
        runaways.push_back(contents->GetWeakPtr());
      }
    }
    pages.emplace(*page, now);
  }
  // Closed pages go with it.
  pages_ = std::move(pages);
  for (const auto& contents : runaways) {
    for (Observer& observer : observers_) {
      if (contents) {
        observer.OnRunawayPage(contents.get());
      }
    }
  }
}

void MemoryWatch::GiveMemoryBack() {
#if BUILDFLAG(IS_MAC)
  const bool log = TestValues().first > 0;
  auto footprint = [] {
    task_vm_info_data_t info;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    return task_info(mach_task_self(), TASK_VM_INFO,
                     reinterpret_cast<task_info_t>(&info),
                     &count) == KERN_SUCCESS
               ? static_cast<int64_t>(info.phys_footprint)
               : int64_t{0};
  };
  const int64_t before = log ? footprint() : 0;
  const base::TimeTicks start = base::TimeTicks::Now();
#endif
  ::partition_alloc::MemoryReclaimer::Instance()->ReclaimAll();
#if BUILDFLAG(IS_MAC)
  malloc_zone_pressure_relief(nullptr, 0);
  if (log) {
    LOG(WARNING) << "BroMemory: " << (before >> 20) << " -> "
                 << (footprint() >> 20) << " MB in "
                 << (base::TimeTicks::Now() - start).InMillisecondsF()
                 << " ms";
  }
#endif
}

}  // namespace bro
