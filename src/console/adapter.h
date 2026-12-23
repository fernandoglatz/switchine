#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace switchine {

enum class AdapterState {
  Missing,
  NoAccess,  ///< there, but this app may not open it: no WinUSB driver, or no udev rule
  Ready
};

struct AdapterInfo {
  AdapterState state = AdapterState::Missing;
  std::string id;                   ///< "2357:0604"
  std::uint8_t bus = 0;             ///< Linux and macOS
  std::vector<std::uint8_t> ports;  ///< Linux and macOS
};

/// The first supported USB adapter. The computer's own Bluetooth is never one.
AdapterInfo find_adapter();
/// Tie the Bluetooth stack to that adapter, before it starts.
void select_adapter(const AdapterInfo& adapter);

struct UsbId {
  std::uint16_t vendor, product;
};
/// Those with the Realtek RTL8761BU chip the stack loads the firmware of.
inline constexpr UsbId kSupportedAdapters[] = {{0x2357, 0x0604}, {0x0bda, 0x8771}};

}  // namespace switchine
