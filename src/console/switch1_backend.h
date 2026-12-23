#pragma once

#include "s2c_backend.h"

namespace switchine {

/// The first Switch, over Bluetooth Classic.
std::unique_ptr<ConsoleBackend> make_switch1_backend(BackendPaths paths);

}  // namespace switchine
