#ifndef BRO_BROWSER_UI_RESOURCE_SAMPLER_H_
#define BRO_BROWSER_UI_RESOURCE_SAMPLER_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <map>

#include "base/containers/flat_map.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "chrome/browser/task_manager/task_manager_observer.h"
#include "components/performance_manager/public/resource_attribution/query_results.h"
#include "components/performance_manager/public/resource_attribution/resource_contexts.h"
#include "components/sessions/core/session_id.h"
#include "ui/gfx/image/image_skia.h"

namespace content {
class WebContents;
}

namespace bro {

// "412 Mo", "1,2 Go" (decimal units, like macOS).
std::u16string FormatMemory(int64_t bytes);

// What the browser uses, while the resources dashboard (⌥⌘R) is open, every
// 2 s: each process's memory from Chromium's task manager (as its own window
// shows it), CPU from Resource Attribution (the task manager's reads 0 on
// macOS here), per page as the sidebar shows it on hover. Nothing is
// measured when it is closed.
class ResourceSampler : public task_manager::TaskManagerObserver {
 public:
  struct Usage {
    std::u16string title;
    gfx::ImageSkia icon;
    int64_t bytes = 0;
    double cpu = 0;  // % of one core.
  };

  // `on_refreshed` runs after each refresh.
  explicit ResourceSampler(base::RepeatingClosure on_refreshed);
  ResourceSampler(const ResourceSampler&) = delete;
  ResourceSampler& operator=(const ResourceSampler&) = delete;
  ~ResourceSampler() override;

  // False until the first CPU measure (two samples).
  bool ready() const { return ready_; }
  // The CPU of `contents`' page: its process's, shared among the pages it
  // shows.
  std::optional<double> TabCpu(const content::WebContents* contents) const;
  const std::vector<Usage>& extensions() const { return extensions_; }
  // The browser itself: its main process, GPU, network and other services.
  const Usage& browser() const { return browser_; }
  // Every process of the browser, tabs included.
  const Usage& total() const { return total_; }

  // task_manager::TaskManagerObserver:
  void OnTasksRefreshed(const task_manager::TaskIdList& task_ids) override;

 private:
  void OnCpu(const resource_attribution::QueryResultMap& results);
  // Percent of one core since the previous sample of `context`.
  std::optional<double> CpuSince(
      const resource_attribution::ResourceContext& context,
      const resource_attribution::CPUTimeResult& result);

  base::RepeatingClosure on_refreshed_;
  bool ready_ = false;
  base::flat_map<SessionID, double> tab_cpu_;
  std::vector<Usage> extensions_;
  Usage browser_;
  Usage total_;
  // The render process of each extension in `extensions_`.
  std::vector<int> extension_processes_;
  std::map<resource_attribution::ResourceContext,
           std::pair<base::TimeDelta, base::TimeTicks>>
      last_cpu_;
  bool sampled_once_ = false;
  base::WeakPtrFactory<ResourceSampler> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_RESOURCE_SAMPLER_H_
