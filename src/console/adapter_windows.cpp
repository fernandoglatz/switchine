#include "adapter.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <setupapi.h>

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace switchine {
namespace {

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

}  // namespace

AdapterInfo find_adapter() {
  AdapterInfo best;
  const HDEVINFO set = SetupDiGetClassDevsA(nullptr, "USB", nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
  if (set == INVALID_HANDLE_VALUE) return best;
  SP_DEVINFO_DATA data{};
  data.cbSize = sizeof(data);
  for (DWORD i = 0; best.state != AdapterState::Ready && SetupDiEnumDeviceInfo(set, i, &data); ++i) {
    char instance[512] = {};
    if (!SetupDiGetDeviceInstanceIdA(set, &data, instance, sizeof(instance), nullptr)) continue;
    const std::string name = lower(instance);
    for (const UsbId& id : kSupportedAdapters) {
      char wanted[32];
      std::snprintf(wanted, sizeof(wanted), "vid_%04x&pid_%04x", id.vendor, id.product);
      if (name.find(wanted) == std::string::npos) continue;
      char service[128] = {};
      SetupDiGetDeviceRegistryPropertyA(
          set, &data, SPDRP_SERVICE, nullptr, reinterpret_cast<PBYTE>(service), sizeof(service) - 1, nullptr);
      char text[16];
      std::snprintf(text, sizeof(text), "%04x:%04x", id.vendor, id.product);
      best.id = text;
      best.state = lower(service) == "winusb" ? AdapterState::Ready : AdapterState::NoAccess;
    }
  }
  SetupDiDestroyDeviceInfoList(set);
  return best;
}

// The WinUSB transport only sees adapters given to WinUSB: nothing to choose.
void select_adapter(const AdapterInfo&) {}

}  // namespace switchine
