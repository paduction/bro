#ifndef BRO_BROWSER_ADBLOCK_ADBLOCK_HOOKS_H_
#define BRO_BROWSER_ADBLOCK_ADBLOCK_HOOKS_H_

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/time/time.h"

namespace content {
class RenderFrameHost;
class WebContents;
}  // namespace content

// What Bro's ad blocker blocked, page by page. Dependency-light: Chromium's
// subresource filter reports to it (patch), the sidebar shield reads it.
namespace bro::adblock {

// Whether Bro activates the subresource filter on every site (then
// Chromium's own "intrusive ads blocked" UI stays hidden).
bool IsActive();
void SetActive(bool active);

// What a document blocked, reported by the subresource filter.
struct Blocked {
  int total = 0;
  // Of `total`: blocked by a tracker list's rule (EasyPrivacy; the others
  // are ads), and scripts.
  int trackers = 0;
  int scripts = 0;
};

// Reports from the subresource filter: a document of `frame` blocked its
// first request (the count is at least 1), then, once loaded, `blocked`
// in all. A frame (iframe) whose page `parent` was going to show was
// blocked (counted as an ad).
void OnFirstLoadDisallowed(content::RenderFrameHost* frame);
void OnLoadsDisallowed(content::RenderFrameHost* frame, const Blocked& blocked);
void OnFrameDisallowed(content::RenderFrameHost* parent);

// What was blocked on the page `contents` shows, all frames included.
struct PageBlocked {
  int ads = 0;
  int trackers = 0;
  // Of those: scripts and frames.
  int scripts = 0;
  int frames = 0;
  int total() const { return ads + trackers; }
};
PageBlocked BlockedOnPageDetail(content::WebContents* contents);
int BlockedOnPage(content::WebContents* contents);

// The memory the page does not use thanks to the blocking, estimated (in
// MB): what blocked scripts and frames would have taken, from Bro's
// measurements (see the .cc). An order of magnitude, not a measure.
int EstimatedMemorySavedMb(const PageBlocked& blocked);
// Requests blocked today on every site.
int BlockedToday();
// The day BlockedToday() counts (local midnight).
base::Time TodayStart();
// Restores a count saved before a restart: kept if `day` is today and it is
// more than the count since start-up.
void RestoreToday(base::Time day, int count);

// Runs when a page's count changes.
base::CallbackListSubscription RegisterOnBlockedChanged(
    base::RepeatingCallback<void(content::WebContents*)> callback);

}  // namespace bro::adblock

#endif  // BRO_BROWSER_ADBLOCK_ADBLOCK_HOOKS_H_
