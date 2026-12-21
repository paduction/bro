#include "bro/browser/ui/resource_sampler.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include "base/process/process_handle.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "bro/browser/ui/bro_strings.h"
#include "chrome/browser/task_manager/providers/task.h"
#include "chrome/browser/task_manager/task_manager_interface.h"
#include "chrome/browser/ui/performance_controls/tab_resource_usage_collector.h"
#include "components/performance_manager/public/resource_attribution/page_context.h"
#include "components/performance_manager/public/resource_attribution/process_context.h"
#include "components/performance_manager/public/resource_attribution/queries.h"
#include "components/sessions/content/session_tab_helper.h"
#include "content/public/browser/web_contents.h"

namespace bro {

std::u16string FormatMemory(int64_t bytes) {
  if (bytes >= 1'000'000'000) {
    std::u16string go = base::NumberToString16(bytes / 100'000'000 / 10.0);
    // A decimal comma in French.
    if (IsFrench()) {
      std::ranges::replace(go, u'.', u',');
    }
    return Tr(u"$1 Go", {go});
  }
  return Tr(u"$1 Mo",
            {base::NumberToString16(std::max<int64_t>(1, bytes / 1'000'000))});
}

ResourceSampler::ResourceSampler(base::RepeatingClosure on_refreshed)
    : task_manager::TaskManagerObserver(
          base::Seconds(2),
          task_manager::REFRESH_TYPE_MEMORY_FOOTPRINT),
      on_refreshed_(std::move(on_refreshed)) {
  browser_.title = Tr(u"Bro : navigateur, GPU et services");
  task_manager::TaskManagerInterface::GetTaskManager()->AddObserver(this);
}

ResourceSampler::~ResourceSampler() {
  task_manager::TaskManagerInterface::GetTaskManager()->RemoveObserver(this);
}

std::optional<double> ResourceSampler::TabCpu(
    const content::WebContents* contents) const {
  auto it = tab_cpu_.find(sessions::SessionTabHelper::IdForTab(contents));
  return it == tab_cpu_.end() ? std::nullopt : std::make_optional(it->second);
}

void ResourceSampler::OnTasksRefreshed(
    const task_manager::TaskIdList& task_ids) {
  task_manager::TaskManagerInterface* manager = observed_task_manager();
  extensions_.clear();
  extension_processes_.clear();
  browser_.bytes = 0;
  total_.bytes = 0;
  // A process counts once, though it runs several tasks (frames, workers).
  std::set<base::ProcessId> counted;
  for (task_manager::TaskId id : task_ids) {
    const int64_t bytes = static_cast<int64_t>(
        manager->GetMemoryFootprintUsage(id).value_or(base::ByteSize())
            .InBytes());
    const bool first = counted.insert(manager->GetProcessId(id)).second;
    if (first) {
      total_.bytes += bytes;
    }
    switch (manager->GetType(id)) {
      case task_manager::Task::RENDERER:
      case task_manager::Task::GUEST:
      case task_manager::Task::DEDICATED_WORKER:
      case task_manager::Task::SHARED_WORKER:
      case task_manager::Task::SERVICE_WORKER:
        // Pages and what runs in their processes.
        break;
      case task_manager::Task::EXTENSION:
        extensions_.push_back({manager->GetTitle(id), manager->GetIcon(id),
                               bytes, 0});
        extension_processes_.push_back(
            manager->GetChildProcessUniqueId(id).GetUnsafeValue());
        break;
      default:
        if (first) {
          browser_.bytes += bytes;
        }
        break;
    }
  }
  // Fresh tab memory, as the sidebar shows it on hover.
  if (auto* collector = TabResourceUsageCollector::Get()) {
    collector->ImmediatelyRefreshMetricsForAllTabs();
  }
  resource_attribution::QueryBuilder()
      .AddAllContextsOfType<resource_attribution::ProcessContext>()
      .AddAllContextsOfType<resource_attribution::PageContext>()
      .AddResourceType(resource_attribution::ResourceType::kCPUTime)
      .QueryOnce(base::BindOnce(&ResourceSampler::OnCpu,
                                weak_factory_.GetWeakPtr()));
}

std::optional<double> ResourceSampler::CpuSince(
    const resource_attribution::ResourceContext& context,
    const resource_attribution::CPUTimeResult& result) {
  const base::TimeTicks time = result.metadata.measurement_time;
  auto [it, inserted] = last_cpu_.try_emplace(
      context, std::pair(result.cumulative_cpu, time));
  if (inserted) {
    return std::nullopt;
  }
  const auto [last_cpu, last_time] = it->second;
  it->second = {result.cumulative_cpu, time};
  if (time <= last_time) {
    return std::nullopt;
  }
  // Share of one core, as Activity Monitor shows it.
  return std::max(0.0, 100.0 * (result.cumulative_cpu - last_cpu) /
                           (time - last_time));
}

void ResourceSampler::OnCpu(
    const resource_attribution::QueryResultMap& results) {
  tab_cpu_.clear();
  browser_.cpu = 0;
  total_.cpu = 0;
  std::map<int, double> renderer_cpu;
  for (const auto& [context, result] : results) {
    if (!result.cpu_time_result) {
      continue;
    }
    const std::optional<double> cpu = CpuSince(context, *result.cpu_time_result);
    if (!cpu) {
      continue;
    }
    if (const auto* page =
            std::get_if<resource_attribution::PageContext>(&context)) {
      if (content::WebContents* contents = page->GetWebContents()) {
        tab_cpu_[sessions::SessionTabHelper::IdForTab(contents)] = *cpu;
      }
    } else if (const auto* process =
                   std::get_if<resource_attribution::ProcessContext>(
                       &context)) {
      total_.cpu += *cpu;
      if (process->IsRenderProcessContext()) {
        renderer_cpu[process->GetRenderProcessHostId().value().GetUnsafeValue()] =
            *cpu;
      } else {
        browser_.cpu += *cpu;
      }
    }
  }
  for (size_t i = 0; i < extensions_.size(); ++i) {
    auto it = renderer_cpu.find(extension_processes_[i]);
    extensions_[i].cpu = it == renderer_cpu.end() ? 0 : it->second;
  }
  // The first sample only starts the CPU measures.
  ready_ = sampled_once_;
  sampled_once_ = true;
  on_refreshed_.Run();
}

}  // namespace bro
