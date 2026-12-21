#ifndef BRO_BROWSER_UI_MEMORY_WATCH_H_
#define BRO_BROWSER_UI_MEMORY_WATCH_H_

#include <cstdint>
#include <map>
#include <utility>

#include "base/memory/memory_pressure_listener.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/performance_controls/tab_resource_usage_collector.h"
#include "components/performance_manager/public/resource_attribution/page_context.h"
#include "components/performance_manager/public/resource_attribution/query_results.h"

namespace content {
class WebContents;
}

namespace bro {

// What keeps Bro light besides idle tabs freezing then sleeping
// (SpacesController): a page that runs away, a Mac short of memory, and the
// memory given back once tabs are closed. One for every window, and nearly
// free: the pages' memory is what Chromium already reads every 2 min for the
// sidebar's hover cards, their CPU one read a minute.
class MemoryWatch : public base::MemoryPressureListener,
                    public TabResourceUsageCollector::Observer {
 public:
  class Observer : public base::CheckedObserver {
   public:
    // The Mac is short of memory (`critical`: very).
    virtual void OnMemoryShort(bool critical) {}
    // The page runs away: at each check while it does.
    virtual void OnRunawayPage(content::WebContents* contents) {}
    // The pages' memory was read again (TabResourceUsageTabHelper).
    virtual void OnPagesMeasured() {}
  };

  // A page is heavy from an eighth of the Mac's memory, 2 to 6 GB.
  static int64_t HeavyPageBytes();
  // A page runs away when its CPU stays above this share of a core for
  // kRunawayChecks checks in a row.
  static constexpr double kRunawayCpu = 70;
  static constexpr int kRunawayChecks = 3;

  static MemoryWatch& Get();

  MemoryWatch(const MemoryWatch&) = delete;
  MemoryWatch& operator=(const MemoryWatch&) = delete;

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // Tabs were closed or put to sleep: a little later, the main process gives
  // back what it kept for them.
  void TabsClosed();

  // base::MemoryPressureListener:
  void OnMemoryPressure(base::MemoryPressureLevel level) override;
  // TabResourceUsageCollector::Observer:
  void OnTabResourceMetricsRefreshed() override;

 private:
  friend class base::NoDestructor<MemoryWatch>;

  MemoryWatch();
  ~MemoryWatch() override;

  void CheckCpu();
  void OnCpu(const resource_attribution::QueryResultMap& results);
  void GiveMemoryBack();

  struct Page {
    base::TimeDelta cpu;
    base::TimeTicks time;
    int busy_checks = 0;
  };
  std::map<resource_attribution::PageContext, Page> pages_;

  base::ObserverList<Observer> observers_;
  base::RepeatingTimer cpu_timer_;
  base::RetainingOneShotTimer give_back_timer_;
  base::MemoryPressureListenerRegistration pressure_registration_;
  base::ScopedObservation<TabResourceUsageCollector,
                          TabResourceUsageCollector::Observer>
      memory_observation_{this};
  base::WeakPtrFactory<MemoryWatch> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_MEMORY_WATCH_H_
