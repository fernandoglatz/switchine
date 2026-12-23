#include "adapter.h"

#include <libusb.h>

#include <cstdio>

// BTstack's libusb transport; its header is not part of switch2con's interface.
extern "C" void hci_transport_usb_set_bus_and_path(std::uint8_t bus, int len, std::uint8_t* port_numbers);

namespace switchine {

AdapterInfo find_adapter() {
  AdapterInfo best;
  libusb_context* context = nullptr;
  if (libusb_init(&context) != 0) return best;
  libusb_device** devices = nullptr;
  const ssize_t count = libusb_get_device_list(context, &devices);
  for (ssize_t i = 0; i < count && best.state != AdapterState::Ready; ++i) {
    libusb_device_descriptor d{};
    if (libusb_get_device_descriptor(devices[i], &d) != 0) continue;
    for (const UsbId& id : kSupportedAdapters) {
      if (d.idVendor != id.vendor || d.idProduct != id.product) continue;
      AdapterInfo found;
      char text[16];
      std::snprintf(text, sizeof(text), "%04x:%04x", id.vendor, id.product);
      found.id = text;
      found.bus = libusb_get_bus_number(devices[i]);
      std::uint8_t ports[8];
      const int depth = libusb_get_port_numbers(devices[i], ports, sizeof(ports));
      if (depth > 0) found.ports.assign(ports, ports + depth);
      libusb_device_handle* handle = nullptr;
      found.state = AdapterState::NoAccess;
      if (libusb_open(devices[i], &handle) == 0) {
        libusb_close(handle);
        // Without its place, the stack would take the first Bluetooth it finds.
        if (!found.ports.empty()) found.state = AdapterState::Ready;
      }
      if (best.state == AdapterState::Missing || found.state == AdapterState::Ready) best = found;
    }
  }
  if (count >= 0) libusb_free_device_list(devices, 1);
  libusb_exit(context);
  return best;
}

void select_adapter(const AdapterInfo& adapter) {
  auto ports = adapter.ports;
  hci_transport_usb_set_bus_and_path(adapter.bus, static_cast<int>(ports.size()), ports.data());
}

}  // namespace switchine
