#include "bro/browser/ui/pip_hook.h"

#include "base/no_destructor.h"

namespace bro {

namespace {

PipNewWindowHandler& Handler() {
  static base::NoDestructor<PipNewWindowHandler> handler;
  return *handler;
}

PipDockFactory& DockFactory() {
  static base::NoDestructor<PipDockFactory> factory;
  return *factory;
}

}  // namespace

void SetPipNewWindowHandler(PipNewWindowHandler handler) {
  Handler() = std::move(handler);
}

bool HasPipNewWindowHandler() {
  return !Handler().is_null();
}

void OpenPipVideoInNewWindow(content::WebContents* contents,
                             const gfx::Rect& pip_bounds,
                             bool fullscreen) {
  if (Handler()) {
    Handler().Run(contents, pip_bounds, fullscreen);
  }
}

void SetPipDockFactory(PipDockFactory factory) {
  DockFactory() = std::move(factory);
}

std::unique_ptr<PipDock> CreatePipDock(content::WebContents* contents,
                                       PipDockClient* client) {
  return DockFactory() ? DockFactory().Run(contents, client) : nullptr;
}

bool IsPlaylistContents(content::WebContents* contents) {
  return false;
}

}  // namespace bro
