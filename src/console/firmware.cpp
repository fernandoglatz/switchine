#include "firmware.h"

#include <string>
#include <system_error>

namespace switchine {
namespace fs = std::filesystem;
namespace {

constexpr const char* kFiles[] = {"rtl8761bu_fw", "rtl8761bu_config"};

bool has_content(const fs::path& file) {
  std::error_code ec;
  return fs::is_regular_file(file, ec) && fs::file_size(file, ec) > 0 && !ec;
}

bool complete(const fs::path& directory) {
  return has_content(directory / kFiles[0]) && has_content(directory / kFiles[1]);
}

}  // namespace

bool prepare_firmware(const std::vector<fs::path>& candidates, const fs::path& target) {
  if (complete(target)) return true;
  std::error_code ec;
  fs::create_directories(target, ec);
  for (const fs::path& directory : candidates) {
    // Linux distributions name them .bin.
    for (const char* suffix : {"", ".bin"}) {
      bool copied = true;
      for (const char* file : kFiles) {
        const fs::path source = directory / (std::string(file) + suffix);
        if (!has_content(source)) {
          copied = false;
          break;
        }
        fs::copy_file(source, target / file, fs::copy_options::overwrite_existing, ec);
        if (ec) copied = false;
      }
      if (copied && complete(target)) return true;
    }
  }
  return false;
}

}  // namespace switchine
