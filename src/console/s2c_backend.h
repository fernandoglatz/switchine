#pragma once

#include "console_link.h"

#include <filesystem>
#include <memory>
#include <vector>

namespace switchine {

struct BackendPaths {
  std::filesystem::path data;                   ///< pairing, firmware and log go here
  std::vector<std::filesystem::path> firmware;  ///< where to look for the firmware
};

std::unique_ptr<ConsoleBackend> make_s2c_backend(BackendPaths paths);

}  // namespace switchine
