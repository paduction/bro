#include "bro/browser/spaces/import_root.h"

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/path_service.h"

namespace bro::spaces {

base::FilePath ImportHome() {
  if (IsImportRootFake()) {
    return base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
        kImportRootSwitch);
  }
  base::FilePath home;
  return base::PathService::Get(base::DIR_HOME, &home) ? home
                                                       : base::FilePath();
}

bool IsImportRootFake() {
  return base::CommandLine::ForCurrentProcess()->HasSwitch(kImportRootSwitch);
}

}  // namespace bro::spaces
