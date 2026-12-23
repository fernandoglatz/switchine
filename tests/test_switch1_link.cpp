// The first Switch's backend and the real BTstack, against a simulated adapter
// with a simulated console behind it. It takes the place of the USB transport.
#include "console/switch1_backend.h"

#include <doctest.h>
#include <switch2con.h>

#include <algorithm>
#include <chrono>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

extern "C" {
#include "btstack.h"
#include "btstack_chipset.h"
#include "hci_transport.h"
}

using namespace switchine;
namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<std::uint8_t>;
constexpr std::uint8_t kEvent = HCI_EVENT_PACKET, kAcl = HCI_ACL_DATA_PACKET;
constexpr std::uint8_t kLink = 0x0b;  // connection handle
constexpr std::uint8_t kControl = 0x40, kInterrupt = 0x41;  // the console's channels
const Bytes kConsole{0xc6, 0xb5, 0xa4, 0x93, 0x82, 0x71};  // address, last byte first

Bytes operator+(Bytes a, const Bytes& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}
Bytes le16(int v) { return {static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8)}; }

class Console {
 public:
  bool awake = true;
  int scan = -1;   ///< 0 hidden, 2 may be called, 3 to be seen as well
  int calls = 0;   ///< by the adapter
  bool linked = false;
  std::vector<Bytes> reports;

  template <class F>
  auto with(F f) {
    std::lock_guard lock(mutex_);
    return f(*this);
  }

  // --- what the console does
  void find_and_pair() {
    with([](Console& c) {
      c.incoming_ = true;
      c.event(0x04, kConsole + Bytes{0x08, 0x25, 0x00, 0x01});
    });
  }
  void ask(std::uint8_t command, const Bytes& args = {}, const Bytes& rumble = {0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40}) {
    with([&](Console& c) { c.data(kInterrupt, Bytes{0xa2, 0x01, 0x00} + rumble + Bytes{command} + args); });
  }
  void hang_up(std::uint8_t reason) {
    with([&](Console& c) { c.drop(reason); });
  }

  // --- the transport's side, on the Bluetooth thread
  void plug(void (*handler)(std::uint8_t, std::uint8_t*, std::uint16_t)) { handler_ = handler; }
  void open() {
    with([](Console& c) {
      c.out_.clear();
      c.sending_ = c.linked = false;
      c.calls = 0;
      c.scan = -1;
    });
    btstack_run_loop_set_timer_handler(&timer_, [](btstack_timer_source_t* t) { static_cast<Console*>(t->context)->deliver(); });
    btstack_run_loop_set_timer_context(&timer_, this);
    again();
  }
  void close() { btstack_run_loop_remove_timer(&timer_); }
  bool idle() {
    return with([](Console& c) { return !c.sending_; });
  }
  void take(std::uint8_t type, const std::uint8_t* packet, int size) {
    with([&](Console& c) {
      c.sending_ = true;
      c.out_.push_back({kEvent, {HCI_EVENT_TRANSPORT_PACKET_SENT, 0}});
      const Bytes p(packet, packet + size);
      if (type == HCI_COMMAND_DATA_PACKET) c.command(p[0] | p[1] << 8, Bytes(p.begin() + 3, p.end()));
      if (type == kAcl) c.acl(p);
    });
  }

 private:
  void again() {
    btstack_run_loop_set_timer(&timer_, 1);
    btstack_run_loop_add_timer(&timer_);
  }
  void deliver() {
    again();
    std::pair<std::uint8_t, Bytes> next;
    {
      std::lock_guard lock(mutex_);
      if (out_.empty()) return;
      next = out_.front();
      out_.pop_front();
      if (next.second[0] == HCI_EVENT_TRANSPORT_PACKET_SENT && next.first == kEvent) sending_ = false;
    }
    // BTstack writes in front of what it is given.
    Bytes room(32, 0);
    room.insert(room.end(), next.second.begin(), next.second.end());
    handler_(next.first, room.data() + 32, static_cast<std::uint16_t>(next.second.size()));
  }

  void event(std::uint8_t code, const Bytes& data) {
    out_.push_back({kEvent, Bytes{code, static_cast<std::uint8_t>(data.size())} + data});
  }
  void complete(int op, const Bytes& data) { event(0x0e, Bytes{1} + le16(op) + Bytes{0} + data); }
  void begun(int op) { event(0x0f, Bytes{0, 1} + le16(op)); }

  void command(int op, const Bytes& p) {
    const Bytes link = le16(kLink);
    switch (op) {
      case 0x0405:  // call
        ++calls;
        begun(op);
        incoming_ = false;
        if (awake) up();
        else event(0x03, Bytes{0x04} + link + kConsole + Bytes{1, 0});
        break;
      case 0x0406:
        begun(op);
        drop(0x16);
        break;
      case 0x0409:  // answer the console's call
        begun(op);
        up();
        event(0x31, kConsole);  // the console pairs right away
        break;
      case 0x0411:
        begun(op);
        event(0x17, kConsole);
        break;
      case 0x040b:  // here is our key
        complete(op, kConsole);
        event(0x06, Bytes{Bytes(p.begin() + 6, p.begin() + 22) == key_ ? std::uint8_t{0} : std::uint8_t{6}} + link);
        break;
      case 0x040c:  // no key
        complete(op, kConsole);
        event(0x06, Bytes{0x06} + link);
        break;
      case 0x0413:
        begun(op);
        event(0x08, Bytes{0} + link + Bytes{1});
        break;
      case 0x041b:
        begun(op);
        event(0x0b, Bytes{0} + link + features());
        break;
      case 0x041c:
        begun(op);
        event(0x23, Bytes{0} + link + Bytes{p[2], 1} + (p[2] == 0 ? features() : Bytes{1, 0, 0, 0, 0, 0, 0, 0}));
        break;
      case 0x042b:
        complete(op, kConsole);
        event(0x32, kConsole + Bytes{0x03, 0x00, 0x04});
        event(0x33, kConsole + Bytes{1, 2, 3, 0});
        break;
      case 0x042c:
        complete(op, kConsole);
        event(0x36, Bytes{0} + kConsole);
        event(0x18, kConsole + key_ + Bytes{0x04});
        event(0x08, Bytes{0} + link + Bytes{1});
        connect(0x11, kControl);
        break;
      case 0x0c1a:
        scan = p[0];
        complete(op, {});
        break;
      case 0x1001: complete(op, {0x0a, 0, 0, 0x0a, 0x02, 0, 0, 0}); break;
      case 0x1002: {
        Bytes known(64, 0);
        known[14] = 0x80;  // read buffer size
        complete(op, known);
        break;
      }
      case 0x1003: complete(op, features()); break;
      case 0x1005: complete(op, {0xfd, 0x03, 0x40, 0x08, 0x00, 0x08, 0x00}); break;
      case 0x1009: complete(op, {0x06, 0x05, 0x04, 0x03, 0x02, 0x00}); break;
      case 0x1408: complete(op, link + Bytes{16}); break;
      case 0x0803:
      case 0x080b: begun(op); break;
      default: complete(op, Bytes(64, 0)); break;
    }
  }
  // Role switch, sniff, simple pairing, LE.
  static Bytes features() { return {0xff, 0xff, 0x8f, 0xfe, 0xdb, 0xff, 0x5b, 0x07}; }

  void up() {
    linked = true;
    theirs_.clear();
    event(0x03, Bytes{0} + le16(kLink) + kConsole + Bytes{1, 0});
  }
  void drop(std::uint8_t reason) {
    if (!linked) return;
    linked = false;
    event(0x05, Bytes{0} + le16(kLink) + Bytes{reason});
  }

  void send(int channel, const Bytes& payload) {
    const Bytes frame = le16(static_cast<int>(payload.size())) + le16(channel) + payload;
    out_.push_back({kAcl, le16(kLink | 0x2000) + le16(static_cast<int>(frame.size())) + frame});
  }
  void signal(std::uint8_t code, std::uint8_t id, const Bytes& d) {
    send(1, Bytes{code, id} + le16(static_cast<int>(d.size())) + d);
  }
  void data(std::uint8_t channel, const Bytes& payload) {
    if (linked && theirs_.count(channel)) send(theirs_[channel], payload);
  }
  void connect(int service, std::uint8_t channel) { signal(0x02, ++id_, le16(service) + le16(channel)); }
  void opened(std::uint8_t mine, int theirs) {
    theirs_[mine] = theirs;
    signal(0x04, ++id_, le16(theirs) + le16(0));
  }

  void acl(const Bytes& p) {
    event(0x13, Bytes{1} + le16(kLink) + le16(1));
    const int channel = p[6] | p[7] << 8;
    const Bytes d(p.begin() + 8, p.end());
    if (channel == kInterrupt) reports.push_back(d);
    if (channel != 1) return;
    const std::uint8_t id = d[1];
    const auto word = [&](std::size_t i) { return d[4 + i * 2] | d[5 + i * 2] << 8; };
    switch (d[0]) {
      case 0x02: {
        const std::uint8_t mine = word(0) == 0x11 ? kControl : kInterrupt;
        signal(0x03, id, le16(mine) + le16(word(1)) + le16(0) + le16(0));
        opened(mine, word(1));
        break;
      }
      case 0x03:
        if (word(2) == 0) opened(static_cast<std::uint8_t>(word(1)), word(0));
        break;
      case 0x04: signal(0x05, id, le16(theirs_[static_cast<std::uint8_t>(word(0))]) + le16(0) + le16(0)); break;
      case 0x05:
        if (incoming_ && word(0) == kControl) connect(0x13, kInterrupt);
        break;
      case 0x06: signal(0x07, id, le16(word(0)) + le16(word(1))); break;
      case 0x0a: signal(0x0b, id, le16(word(0)) + le16(1)); break;
      default: break;
    }
  }

  std::mutex mutex_;
  void (*handler_)(std::uint8_t, std::uint8_t*, std::uint16_t) = nullptr;
  btstack_timer_source_t timer_{};
  std::deque<std::pair<std::uint8_t, Bytes>> out_;
  bool sending_ = false, incoming_ = false;
  std::map<std::uint8_t, int> theirs_;
  std::uint8_t id_ = 0;
  Bytes key_{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
};

Console console;

bool within(int ms, const std::function<bool()>& condition) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    if (condition()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return condition();
}
bool seen(const std::function<bool(const Bytes&)>& test) {
  return within(3000, [&] {
    return console.with([&](Console& c) { return std::any_of(c.reports.begin(), c.reports.end(), test); });
  });
}
int calls() {
  return console.with([](Console& c) { return c.calls; });
}
int scan() {
  return console.with([](Console& c) { return c.scan; });
}

}  // namespace

// Instead of BTstack's USB transport and Realtek chipset, and of the USB search.
extern "C" {
const hci_transport_t* hci_transport_usb_instance(void) {
  static const hci_transport_t transport = {
      "simulated",
      [](const void*) {},
      [] { return console.open(), 0; },
      [] { return console.close(), 0; },
      [](void (*handler)(std::uint8_t, std::uint8_t*, std::uint16_t)) { console.plug(handler); },
      [](std::uint8_t) { return console.idle() ? 1 : 0; },
      [](std::uint8_t type, std::uint8_t* packet, int size) { return console.take(type, packet, size), 0; },
      nullptr, nullptr, nullptr};
  return &transport;
}
const btstack_chipset_t* btstack_chipset_realtek_instance(void) {
  static const btstack_chipset_t chipset = {
      "simulated", [](const void*) {}, [](std::uint8_t*) { return BTSTACK_CHIPSET_DONE; }, nullptr, nullptr};
  return &chipset;
}
void btstack_chipset_realtek_set_product_id(std::uint16_t) {}
void btstack_chipset_realtek_set_firmware_folder_path(const char*) {}
void btstack_chipset_realtek_set_config_folder_path(const char*) {}
}
namespace switchine {
AdapterInfo find_adapter() { return {AdapterState::Ready, "simulated", 0, {}}; }
void select_adapter(const AdapterInfo&) {}
}  // namespace switchine

TEST_CASE("the first Switch: pair, play, hang up, call, forget") {
  const fs::path data = fs::temp_directory_path() / "switchine-switch1";
  fs::remove_all(data);
  fs::create_directories(data);
  const auto backend = make_switch1_backend({data, {}});
  const auto ready = [&] { return backend->state().ready; };

  MESSAGE("a new one waits to be found, and calls nobody");
  REQUIRE(backend->start({}) == "");
  CHECK_FALSE(backend->state().paired);
  REQUIRE(within(1000, [] { return scan() == 2; }));
  backend->wake();
  backend->pair();
  REQUIRE(within(1000, [] { return scan() == 3; }));
  CHECK(calls() == 0);

  MESSAGE("the console finds it, pairs, and asks");
  console.find_and_pair();
  REQUIRE(seen([](const Bytes& r) { return r.size() == 50 && r[0] == 0xa1 && r[1] == 0x30; }));
  CHECK_FALSE(ready());
  console.ask(0x02);
  CHECK(seen([](const Bytes& r) {
    return r[1] == 0x21 && r[14] == 0x82 && r[15] == 0x02 && Bytes(r.begin() + 20, r.begin() + 26) == Bytes{0x00, 0x02, 0x03, 0x04, 0x05, 0x06};
  }));
  console.ask(0x30, {0x01});
  REQUIRE(within(2000, ready));
  CHECK(backend->state().paired);
  CHECK(within(1000, [] { return scan() == 2; }));

  MESSAGE("a button gets there, vibration comes back");
  ConsoleInput in;
  in.buttons = S2C_BTN_A;
  backend->submit(in);
  CHECK(seen([](const Bytes& r) { return r[1] == 0x30 && r[4] == 0x08; }));
  console.ask(0x00, {}, {0x00, 0xc8, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40});
  RumbleSample felt;
  CHECK(within(2000, [&] {
    RumbleSample r;
    if (backend->next_rumble(r)) felt = r;
    return felt.left > 0.9f;
  }));

  MESSAGE("a console that hangs up or goes to sleep is not called: that would wake it");
  console.hang_up(0x13);
  REQUIRE(within(1000, [&] { return !ready(); }));
  std::this_thread::sleep_for(std::chrono::milliseconds(1300));
  CHECK(calls() == 0);

  MESSAGE("waking calls it, with the key it knows");
  const auto lights = [&] {
    // Asked again and again: only an open channel hears it.
    return within(4000, [&] { return console.ask(0x30, {0x01}), ready(); });
  };
  backend->wake();
  REQUIRE(lights());
  CHECK(calls() == 1);

  MESSAGE("one that got out of reach is called back");
  console.hang_up(0x08);
  REQUIRE(within(1000, [&] { return !ready(); }));
  REQUIRE(lights());
  CHECK(calls() == 2);

  MESSAGE("the next start knows it, and gives up on one that does not answer");
  backend->stop();
  CHECK_FALSE(console.with([](Console& c) { return c.linked; }));
  console.with([](Console& c) { c.awake = false; });
  REQUIRE(backend->start({}) == "");
  CHECK(backend->state().paired);
  CHECK(within(4000, [] { return calls() == 3; }));
  std::this_thread::sleep_for(std::chrono::milliseconds(1300));
  CHECK(calls() == 3);

  MESSAGE("pairing again forgets it for good");
  backend->pair();
  CHECK_FALSE(backend->state().paired);
  REQUIRE(within(1000, [] { return scan() == 3; }));
  backend->stop();
  REQUIRE(backend->start({}) == "");
  CHECK_FALSE(backend->state().paired);
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  CHECK(calls() == 0);
  backend->stop();
  fs::remove_all(data);
}
