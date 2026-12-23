#pragma once

#include <filesystem>
#include <vector>

namespace switchine {

/// Finds the adapter's firmware in one of @p candidates and copies it to
/// @p target under the names the Bluetooth stack wants. False when none has it.
bool prepare_firmware(const std::vector<std::filesystem::path>& candidates, const std::filesystem::path& target);

}  // namespace switchine
