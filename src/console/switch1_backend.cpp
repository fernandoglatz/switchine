#include "switch1_backend.h"

#include "core/pro_controller.h"
#include "firmware.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <system_error>

#if defined(_WIN32)
#include <windows.h>
#endif
extern "C" {
#include "btstack.h"
#include "btstack_chipset_realtek.h"
#include "btstack_tlv.h"
#include "classic/btstack_link_key_db_tlv.h"
#include "classic/device_id_server.h"
#include "classic/hid_device.h"
#include "classic/sdp_server.h"
#include "hci_dump.h"
#include "hci_transport_usb.h"
#if defined(_WIN32)
#include "btstack_run_loop_windows.h"
#include "btstack_tlv_windows.h"
#else
#include "btstack_run_loop_posix.h"
#include "btstack_tlv_posix.h"
#endif
}

namespace switchine {
namespace {

using Clock = std::chrono::steady_clock;

constexpr auto kStartTimeout = std::chrono::seconds(30);
constexpr int kTickMs = 3;
constexpr int kStopMs = 1500;
constexpr int kCalls = 3;              // to a console that does not answer
constexpr int kCallAgainMs = 1000;
constexpr std::uint16_t kCallTimeout = 0x2000;  // 5 s, in slots of 0.625 ms
constexpr std::uint32_t kGamepad = 0x002508;
constexpr long kMaxLog = 8 * 1024 * 1024;

const std::uint8_t kDescriptor[] = {
    0x05, 0x01, 0x09, 0x05, 0xa1, 0x01, 0x06, 0x01, 0xff, 0x85, 0x21, 0x09, 0x21, 0x75, 0x08, 0x95,
    0x30, 0x81, 0x02, 0x85, 0x30, 0x09, 0x30, 0x75, 0x08, 0x95, 0x30, 0x81, 0x02, 0x85, 0x31, 0x09,
    0x31, 0x75, 0x08, 0x96, 0x69, 0x01, 0x81, 0x02, 0x85, 0x32, 0x09, 0x32, 0x75, 0x08, 0x96, 0x69,
    0x01, 0x81, 0x02, 0x85, 0x33, 0x09, 0x33, 0x75, 0x08, 0x96, 0x69, 0x01, 0x81, 0x02, 0x85, 0x3f,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x10, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x10, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x39, 0x15, 0x00, 0x25, 0x07, 0x75, 0x04, 0x95, 0x01, 0x81, 0x42, 0x05, 0x09,
    0x75, 0x04, 0x95, 0x01, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x33, 0x09, 0x34,
    0x16, 0x00, 0x00, 0x27, 0xff, 0xff, 0x00, 0x00, 0x75, 0x10, 0x95, 0x04, 0x81, 0x02, 0x06, 0x01,
    0xff, 0x85, 0x01, 0x09, 0x01, 0x75, 0x08, 0x95, 0x30, 0x91, 0x02, 0x85, 0x10, 0x09, 0x10, 0x75,
    0x08, 0x95, 0x30, 0x91, 0x02, 0x85, 0x11, 0x09, 0x11, 0x75, 0x08, 0x95, 0x30, 0x91, 0x02, 0x85,
    0x12, 0x09, 0x12, 0x75, 0x08, 0x95, 0x30, 0x91, 0x02, 0xc0,
};

#if defined(_WIN32)
using TlvContext = btstack_tlv_windows_t;
const btstack_run_loop_t* run_loop() { return btstack_run_loop_windows_get_instance(); }
const btstack_tlv_t* open_tlv(TlvContext* context, const char* path) { return btstack_tlv_windows_init_instance(context, path); }
void close_tlv(TlvContext* context) {
  if (context->file != INVALID_HANDLE_VALUE) CloseHandle(context->file);
  context->file = INVALID_HANDLE_VALUE;
  btstack_tlv_windows_deinit(context);
}
#else
using TlvContext = btstack_tlv_posix_t;
const btstack_run_loop_t* run_loop() { return btstack_run_loop_posix_get_instance(); }
const btstack_tlv_t* open_tlv(TlvContext* context, const char* path) { return btstack_tlv_posix_init_instance(context, path); }
void close_tlv(TlvContext* context) {
  if (context->file) std::fclose(context->file);
  context->file = nullptr;
  btstack_tlv_posix_deinit(context);
}
#endif

/// BTstack runs on a thread of its own, from start to stop. Everything of it is
/// called there only: the other threads leave their wishes in the atomics and
/// under the mutex, and a timer picks them up. BTstack calls back from within its
/// own functions, so none of them is called with the mutex held.
class Switch1Backend final : public ConsoleBackend {
 public:
  explicit Switch1Backend(BackendPaths paths) : paths_(std::move(paths)) {}
  ~Switch1Backend() override { stop(); }

  AdapterInfo find_adapter() override { return switchine::find_adapter(); }
  bool prepare_firmware() override { return switchine::prepare_firmware(paths_.firmware, firmware_dir()); }

  std::string start(const AdapterInfo& adapter) override {
    stop();
    select_adapter(adapter);
    stop_ = pair_ = wake_ = ready_ = paired_ = false;
    {
      std::lock_guard lock(mutex_);
      started_ = false;
      error_.clear();
      rumble_.reset();
    }
    thread_ = std::thread([this] { run(); });
    std::unique_lock lock(mutex_);
    const bool answered = changed_.wait_for(lock, kStartTimeout, [this] { return started_ || !error_.empty(); });
    const std::string error = answered ? error_ : kNoAnswer;
    lock.unlock();
    if (!error.empty()) stop();
    return error;
  }

  std::string pair() override {
    paired_ = false;
    pair_ = true;
    return {};
  }
  std::string wake() override {
    wake_ = true;
    return {};
  }

  void stop() override {
    stop_ = true;
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
    ready_ = false;
  }

  State state() override { return {ready_, paired_, 0}; }

  void submit(const ConsoleInput& input) override {
    std::lock_guard lock(mutex_);
    controller_.input(input, now());
  }

  bool next_rumble(RumbleSample& out) override {
    std::unique_lock lock(mutex_);
    changed_.wait_for(lock, std::chrono::milliseconds(50), [this] { return rumble_.has_value() || stop_; });
    if (!rumble_) {
      lock.unlock();
      if (stop_) std::this_thread::sleep_for(std::chrono::milliseconds(20));
      return false;
    }
    out = *rumble_;
    rumble_.reset();
    return true;
  }

 private:
  static constexpr const char* kNoAnswer =
      "The Bluetooth adapter did not answer. Unplug it, plug it back in and try again.";

  static std::int64_t now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
  }
  std::filesystem::path firmware_dir() const { return paths_.data / "firmware"; }

  // --- the Bluetooth thread --------------------------------------------------

  void run() {
    self_ = this;
    open_log();
    hci_dump_init(dump());
    btstack_memory_init();
    btstack_run_loop_init(run_loop());
    hci_init(hci_transport_usb_instance(), nullptr);

    const std::string firmware = firmware_dir().string();
    btstack_chipset_realtek_set_product_id(0x8771);
    btstack_chipset_realtek_set_firmware_folder_path(firmware.c_str());
    btstack_chipset_realtek_set_config_folder_path(firmware.c_str());
    hci_set_chipset(btstack_chipset_realtek_instance());
    hci_enable_custom_pre_init();

    l2cap_init();
    sdp_init();
    gap_set_local_name("Pro Controller");
    gap_set_class_of_device(kGamepad);
    gap_set_default_link_policy_settings(LM_LINK_POLICY_ENABLE_ROLE_SWITCH | LM_LINK_POLICY_ENABLE_SNIFF_MODE);
    gap_set_allow_role_switch(true);
    gap_set_page_timeout(kCallTimeout);
    gap_set_bondable_mode(1);
    gap_ssp_set_io_capability(SSP_IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
    gap_ssp_set_authentication_requirement(SSP_IO_AUTHREQ_MITM_PROTECTION_NOT_REQUIRED_GENERAL_BONDING);
    gap_ssp_set_auto_accept(1);

    hid_sdp_record_t record{};
    record.hid_device_subclass = kGamepad & 0xff;
    record.hid_country_code = 33;
    record.hid_virtual_cable = 1;
    record.hid_remote_wake = 1;
    record.hid_reconnect_initiate = 1;
    record.hid_normally_connectable = true;
    record.hid_boot_device = false;
    record.hid_ssr_host_max_latency = 0xffff;
    record.hid_ssr_host_min_timeout = 0xffff;
    record.hid_supervision_timeout = 3200;
    record.hid_descriptor = kDescriptor;
    record.hid_descriptor_size = sizeof(kDescriptor);
    record.device_name = "Wireless Gamepad";
    std::fill(std::begin(hid_record_), std::end(hid_record_), std::uint8_t{0});
    hid_create_sdp_record(hid_record_, 0x10001, &record);
    sdp_register_service(hid_record_);
    std::fill(std::begin(id_record_), std::end(id_record_), std::uint8_t{0});
    device_id_create_sdp_record(id_record_, 0x10002, DEVICE_ID_VENDOR_ID_SOURCE_USB, 0x057e, 0x2009, 0x0001);
    sdp_register_service(id_record_);

    hid_device_init(false, sizeof(kDescriptor), kDescriptor);
    // The console leaves out the zeros at the end.
    hid_device_accept_truncated_hid_reports(true);
    hid_device_register_packet_handler(&on_packet);
    hid_device_register_report_data_callback(&on_report);
    hci_events_ = {};
    hci_events_.callback = &on_packet;
    hci_add_event_handler(&hci_events_);

    connection_ = 0;
    connected_ = calling_ = sending_ = pairing_ = false;
    calls_ = 0;
    call_at_ = 0;
    leaving_ = false;
    btstack_run_loop_set_timer_handler(&timer_, &on_timer);
    btstack_run_loop_set_timer(&timer_, kTickMs);
    btstack_run_loop_add_timer(&timer_);

    hci_power_control(HCI_POWER_ON);
    btstack_run_loop_execute();

    btstack_run_loop_remove_timer(&timer_);
    // Left open, the transport would not open again at the next start.
    hci_transport_usb_instance()->close();
    hid_device_deinit();
    sdp_deinit();
    l2cap_deinit();
    hci_remove_event_handler(&hci_events_);
    hci_deinit();
    btstack_run_loop_deinit();
    if (tlv_) close_tlv(&tlv_context_);
    tlv_ = nullptr;
    hci_dump_init(nullptr);
    if (log_) std::fclose(log_);
    log_ = nullptr;
    ready_ = false;
    self_ = nullptr;
  }

  static void on_timer(btstack_timer_source_t* timer) {
    self_->tick();
    btstack_run_loop_set_timer(timer, kTickMs);
    btstack_run_loop_add_timer(timer);
  }

  void tick() {
    const std::int64_t time = now();
    if (stop_) {
      if (!leaving_) {
        leaving_ = true;
        leave_at_ = time + kStopMs;
        // It says goodbye to the console first, which takes a few turns.
        hci_power_control(HCI_POWER_OFF);
      }
      if (hci_get_state() == HCI_STATE_OFF || time >= leave_at_) btstack_run_loop_trigger_exit();
      return;
    }
    if (!tlv_) return;  // still starting
    if (pair_.exchange(false)) {
      say("pairing: forgetting the console known before");
      if (connected_) hid_device_disconnect(connection_);
      gap_delete_all_link_keys();
      pairing_ = true;
      calls_ = 0;
      gap_discoverable_control(1);
    }
    if (wake_.exchange(false) && !connected_ && !pairing_ && known_) {
      calls_ = kCalls;
      call_at_ = time;
    }
    if (calls_ > 0 && !connected_ && !calling_ && time >= call_at_) {
      --calls_;
      say("calling the console");
      // A sleeping console wakes up when a controller it knows calls.
      calling_ = hid_device_connect(console_, &connection_) == ERROR_CODE_SUCCESS;
      call_at_ = time + kCallAgainMs;
    }
    if (connected_ && !sending_) {
      {
        std::lock_guard lock(mutex_);
        sending_ = controller_.due(time);
      }
      // It may say so before it returns, which takes the lock again.
      if (sending_) hid_device_request_can_send_now_event(connection_);
    }
  }

  void working() {
    bd_addr_t address;
    gap_local_bd_addr(address);
    std::array<std::uint8_t, 6> own{};
    std::copy(std::begin(address), std::end(address), own.begin());
    std::error_code ec;
    std::filesystem::create_directories(paths_.data / "pairing", ec);
    tlv_file_ =
        (paths_.data / "pairing" / ("switch1_" + std::string(bd_addr_to_str_with_delimiter(address, '-')) + ".tlv")).string();
    tlv_ = open_tlv(&tlv_context_, tlv_file_.c_str());
    btstack_tlv_set_instance(tlv_, &tlv_context_);
    hci_set_link_key_db(btstack_link_key_db_tlv_get_instance(tlv_, &tlv_context_));

    known_ = false;
    btstack_link_key_iterator_t it;
    if (gap_link_key_iterator_init(&it)) {
      link_key_t key;
      link_key_type_t type;
      known_ = gap_link_key_iterator_get_next(&it, console_, key, &type) != 0;
      gap_link_key_iterator_done(&it);
    }
    paired_ = known_;
    calls_ = known_ ? kCalls : 0;
    gap_connectable_control(1);
    std::lock_guard lock(mutex_);
    controller_ = ProController(own);
    started_ = true;
    changed_.notify_all();
  }

  void fail(const char* error) {
    std::lock_guard lock(mutex_);
    if (!started_) error_ = error;
    changed_.notify_all();
  }

  static void on_packet(std::uint8_t type, std::uint16_t, std::uint8_t* packet, std::uint16_t) {
    if (type == HCI_EVENT_PACKET && self_) self_->event(packet);
  }

  void event(const std::uint8_t* packet) {
    switch (hci_event_packet_get_type(packet)) {
      case BTSTACK_EVENT_STATE:
        if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING && !tlv_) working();
        break;
      case BTSTACK_EVENT_POWERON_FAILED:
        fail(kNoAnswer);
        break;
      case HCI_EVENT_DISCONNECTION_COMPLETE:
        say("disconnected, reason %02x", hci_event_disconnection_complete_get_reason(packet));
        // Out of reach for a moment: call it back. A console that hung up, or
        // went to sleep, is left alone: calling would wake it.
        if (hci_event_disconnection_complete_get_reason(packet) == ERROR_CODE_CONNECTION_TIMEOUT && known_ && !pairing_) {
          calls_ = kCalls;
          call_at_ = now() + kCallAgainMs;
        }
        break;
      case HCI_EVENT_HID_META:
        hid_event(packet);
        break;
      default:
        break;
    }
  }

  void hid_event(const std::uint8_t* packet) {
    switch (hci_event_hid_meta_get_subevent_code(packet)) {
      case HID_SUBEVENT_CONNECTION_OPENED: {
        calling_ = false;
        const std::uint8_t status = hid_subevent_connection_opened_get_status(packet);
        say("connection opened, status %02x", status);
        if (status != ERROR_CODE_SUCCESS) {
          call_at_ = now() + kCallAgainMs;
          break;
        }
        connection_ = hid_subevent_connection_opened_get_hid_cid(packet);
        hid_subevent_connection_opened_get_bd_addr(packet, console_);
        connected_ = true;
        sending_ = false;
        known_ = paired_ = true;
        calls_ = 0;
        std::lock_guard lock(mutex_);
        controller_.connected();
        break;
      }
      case HID_SUBEVENT_CONNECTION_CLOSED: {
        say("connection closed");
        calling_ = connected_ = sending_ = false;
        ready_ = false;
        std::lock_guard lock(mutex_);
        controller_.connected();
        break;
      }
      case HID_SUBEVENT_CAN_SEND_NOW: {
        sending_ = false;
        if (!connected_) break;
        std::uint8_t message[1 + std::tuple_size_v<ProController::Report>];
        message[0] = 0xa1;  // data, input
        {
          std::lock_guard lock(mutex_);
          const auto report = controller_.next(now());
          std::copy(report.begin(), report.end(), message + 1);
        }
        hid_device_send_interrupt_message(connection_, message, sizeof(message));
        break;
      }
      default:
        break;
    }
  }

  static void on_report(std::uint16_t, hid_report_type_t, std::uint16_t id, int size, std::uint8_t* data) {
    if (self_ && size > 0) self_->report(static_cast<std::uint8_t>(id), data, static_cast<std::size_t>(size));
  }

  void report(std::uint8_t id, const std::uint8_t* data, std::size_t size) {
    if (id == 0x01 && size > 10) say("asked %02x %02x %02x", data[9], data[10], size > 11 ? data[11] : 0);
    bool accepted = false;
    {
      std::lock_guard lock(mutex_);
      const auto rumble = controller_.receive(id, data, size);
      if (rumble) feel(*rumble);
      accepted = !ready_ && controller_.ready();
    }
    if (accepted) {
      ready_ = true;
      pairing_ = false;
      gap_discoverable_control(0);
    }
  }

  void feel(const ProController::Rumble& rumble) {
    if (rumble.left > 0 || rumble.right > 0) {
      RumbleSample& sum = rumble_ ? *rumble_ : rumble_.emplace();
      sum.left = std::max(sum.left, rumble.left);
      sum.right = std::max(sum.right, rumble.right);
      changed_.notify_all();
    } else if (!rumble_) {
      rumble_ = RumbleSample{};  // the end of one
      changed_.notify_all();
    }
  }

  // --- the log ---------------------------------------------------------------

  void open_log() {
    const std::string file = (paths_.data / "bluetooth-switch.log").string();
    std::error_code ec;
    std::filesystem::rename(file, paths_.data / "bluetooth-switch.old.log", ec);
    log_ = std::fopen(file.c_str(), "wb");
    log_from_ = now();
  }
  void say(const char* format, ...) {
    va_list args;
    va_start(args, format);
    write("switchine ", format, args);
    va_end(args);
  }
  void write(const char* who, const char* format, va_list args) {
    if (!log_ || std::ftell(log_) > kMaxLog) return;
    std::fprintf(log_, "%9.3f %s", static_cast<double>(now() - log_from_) / 1000, who);
    std::vfprintf(log_, format, args);
    std::fputc('\n', log_);
    std::fflush(log_);
  }
  static const hci_dump_t* dump() {
    static const hci_dump_t instance = {
        [] {},
        [](std::uint8_t, std::uint8_t, std::uint8_t*, std::uint16_t) {},
        [](int, const char* format, va_list args) {
          if (self_) self_->write("", format, args);
        },
    };
    return &instance;
  }

  inline static Switch1Backend* self_ = nullptr;

  BackendPaths paths_;
  std::thread thread_;
  std::atomic<bool> stop_{true}, pair_{false}, wake_{false}, ready_{false}, paired_{false};

  std::mutex mutex_;  ///< for what follows, up to the blank line
  std::condition_variable changed_;
  bool started_ = false;
  std::string error_;
  ProController controller_;
  std::optional<RumbleSample> rumble_;

  // The Bluetooth thread's own.
  btstack_packet_callback_registration_t hci_events_{};
  btstack_timer_source_t timer_{};
  TlvContext tlv_context_{};
  std::string tlv_file_;  ///< the store keeps a pointer to it
  const btstack_tlv_t* tlv_ = nullptr;
  std::uint8_t hid_record_[600]{}, id_record_[100]{};
  bd_addr_t console_{};
  bool known_ = false;
  std::uint16_t connection_ = 0;
  bool connected_ = false, calling_ = false, sending_ = false, pairing_ = false, leaving_ = false;
  int calls_ = 0;
  std::int64_t call_at_ = 0, leave_at_ = 0;
  std::FILE* log_ = nullptr;
  std::int64_t log_from_ = 0;
};

}  // namespace

std::unique_ptr<ConsoleBackend> make_switch1_backend(BackendPaths paths) {
  return std::make_unique<Switch1Backend>(std::move(paths));
}

}  // namespace switchine
