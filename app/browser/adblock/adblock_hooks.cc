#include "bro/browser/adblock/adblock_hooks.h"

#include "base/containers/flat_map.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "content/public/browser/document_user_data.h"
#include "content/public/browser/page.h"
#include "content/public/browser/page_user_data.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"

namespace bro::adblock {

namespace {

bool g_active = false;

// Each document of a page gets a number: an iframe that loads a new
// document (its RenderFrameHost may be reused) counts anew.
class DocumentKey : public content::DocumentUserData<DocumentKey> {
 public:
  ~DocumentKey() override = default;
  int id() const { return id_; }

 private:
  friend DocumentUserData;
  explicit DocumentKey(content::RenderFrameHost* frame)
      : DocumentUserData(frame), id_(next_id_++) {}

  static int next_id_;
  const int id_;
  DOCUMENT_USER_DATA_KEY_DECL();
};

int DocumentKey::next_id_ = 0;
DOCUMENT_USER_DATA_KEY_IMPL(DocumentKey);

// What each document of a page blocked, and the frames blocked.
class PageCounts : public content::PageUserData<PageCounts> {
 public:
  ~PageCounts() override = default;

  // Returns the change of the page's total.
  int Set(int document, const Blocked& blocked) {
    Blocked& current = per_document_[document];
    const int delta = blocked.total - current.total;
    current = blocked;
    return delta;
  }
  Blocked Get(int document) const {
    auto it = per_document_.find(document);
    return it == per_document_.end() ? Blocked() : it->second;
  }
  void AddFrame() { ++frames_; }

  PageBlocked Sum() const {
    PageBlocked sum;
    for (const auto& [document, blocked] : per_document_) {
      sum.trackers += blocked.trackers;
      sum.ads += blocked.total - blocked.trackers;
      sum.scripts += blocked.scripts;
    }
    sum.ads += frames_;
    sum.frames = frames_;
    return sum;
  }

 private:
  friend PageUserData;
  explicit PageCounts(content::Page& page) : PageUserData(page) {}

  base::flat_map<int, Blocked> per_document_;
  int frames_ = 0;
  PAGE_USER_DATA_KEY_DECL();
};

PAGE_USER_DATA_KEY_IMPL(PageCounts);

struct Today {
  base::Time day;
  int count = 0;
};

Today& TodayCount() {
  static Today today;
  const base::Time midnight = base::Time::Now().LocalMidnight();
  if (today.day != midnight) {
    today.day = midnight;
    today.count = 0;
  }
  return today;
}

base::RepeatingCallbackList<void(content::WebContents*)>& Observers() {
  static base::NoDestructor<
      base::RepeatingCallbackList<void(content::WebContents*)>>
      observers;
  return *observers;
}

// The outermost page: iframes count for the page that shows them.
PageCounts* CountsFor(content::RenderFrameHost* frame) {
  return PageCounts::GetOrCreateForPage(
      frame->GetOutermostMainFrame()->GetPage());
}

void Changed(content::RenderFrameHost* frame, int delta) {
  if (delta == 0) {
    return;
  }
  TodayCount().count += std::max(0, delta);
  Observers().Notify(content::WebContents::FromRenderFrameHost(frame));
}

void Update(content::RenderFrameHost* frame, Blocked blocked, bool at_least) {
  if (!frame) {
    return;
  }
  PageCounts* counts = CountsFor(frame);
  const int id = DocumentKey::GetOrCreateForCurrentDocument(frame)->id();
  if (at_least) {
    const Blocked current = counts->Get(id);
    if (current.total >= blocked.total) {
      return;
    }
    blocked.trackers = current.trackers;
    blocked.scripts = current.scripts;
  }
  Changed(frame, counts->Set(id, blocked));
}

}  // namespace

bool IsActive() {
  return g_active;
}

void SetActive(bool active) {
  g_active = active;
}

void OnFirstLoadDisallowed(content::RenderFrameHost* frame) {
  Update(frame, {.total = 1}, /*at_least=*/true);
}

void OnLoadsDisallowed(content::RenderFrameHost* frame,
                       const Blocked& blocked) {
  Update(frame, blocked, /*at_least=*/false);
}

void OnFrameDisallowed(content::RenderFrameHost* parent) {
  if (!parent) {
    return;
  }
  CountsFor(parent)->AddFrame();
  Changed(parent, 1);
}

PageBlocked BlockedOnPageDetail(content::WebContents* contents) {
  if (!contents) {
    return PageBlocked();
  }
  PageCounts* counts =
      PageCounts::GetForPage(contents->GetPrimaryMainFrame()->GetPage());
  return counts ? counts->Sum() : PageBlocked();
}

int BlockedOnPage(content::WebContents* contents) {
  return BlockedOnPageDetail(contents).total();
}

int EstimatedMemorySavedMb(const PageBlocked& blocked) {
  // MB per blocked element, measured by Bro on 5 news sites (docs/PHASE3.md,
  // 3.4): a blocked script saves about 5 MB (its code, what it builds, what
  // it would have loaded in turn); pixels, beacons and requests, nothing
  // measurable. Too few blocked frames to measure: counted as a script.
  constexpr int kPerScriptOrFrame = 5;
  return kPerScriptOrFrame * (blocked.scripts + blocked.frames);
}

int BlockedToday() {
  return TodayCount().count;
}

base::Time TodayStart() {
  return TodayCount().day;
}

void RestoreToday(base::Time day, int count) {
  Today& today = TodayCount();
  if (day == today.day && count > today.count) {
    today.count = count;
  }
}

base::CallbackListSubscription RegisterOnBlockedChanged(
    base::RepeatingCallback<void(content::WebContents*)> callback) {
  return Observers().Add(std::move(callback));
}

}  // namespace bro::adblock
