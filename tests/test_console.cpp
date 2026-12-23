#include "console/console_link.h"
#include "console/firmware.h"

#include <doctest.h>
#include <switch2con.h>

#include <chrono>
#include <fstream>
#include <vector>

using namespace switchine;
namespace fs = std::filesystem;

namespace {

struct Shared {
  std::mutex mutex;
  AdapterInfo adapter{AdapterState::Ready, "2357:0604", 1, {2}};
  bool firmware = true;
  std::string start_error;
  ConsoleBackend::State state{false, true, 0};
  std::vector<std::string> calls;
  std::vector<ConsoleInput> inputs;
  RumbleSample rumble;
  std::vector<RumbleSample> felt;

  template <class F>
  auto with(F f) {
    std::lock_guard lock(mutex);
    return f(*this);
  }
  std::string log() {
    return with([](Shared& s) {
      std::string out;
      for (const auto& c : s.calls) out += c + " ";
      return out;
    });
  }
};

struct FakeBackend final : ConsoleBackend {
  explicit FakeBackend(Shared& s) : s(s) {}
  Shared& s;
  AdapterInfo find_adapter() override { return s.with([](Shared& x) { return x.adapter; }); }
  bool prepare_firmware() override { return s.with([](Shared& x) { return x.firmware; }); }
  std::string start(const AdapterInfo&) override {
    return s.with([](Shared& x) { return x.calls.push_back("start"), x.start_error; });
  }
  std::string pair() override {
    return s.with([](Shared& x) { return x.calls.push_back("pair"), x.state.paired = false, std::string{}; });
  }
  std::string wake() override {
    return s.with([](Shared& x) { return x.calls.push_back("wake"), std::string{}; });
  }
  void stop() override {
    s.with([](Shared& x) { x.calls.push_back("stop"), x.state.ready = false; });
  }
  State state() override { return s.with([](Shared& x) { return x.state; }); }
  void submit(const ConsoleInput& in) override {
    s.with([&](Shared& x) { x.inputs.push_back(in); });
  }
  bool next_rumble(RumbleSample& out) override {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    out = s.with([](Shared& x) { return x.rumble; });
    return out.left > 0;
  }
};

struct Rig {
  Shared s, old;  ///< of the Switch 2, and of the first Switch
  std::unique_ptr<ConsoleLink> link;
  Rig() = default;
  void open() {
    link = std::make_unique<ConsoleLink>(
        ConsoleLink::Backends{std::make_unique<FakeBackend>(s), std::make_unique<FakeBackend>(old)}, 2, 10);
    link->on_rumble([this](RumbleSample r) { s.with([&](Shared& x) { x.felt.push_back(r); }); });
  }
  bool reaches(Phase phase) {
    for (int i = 0; i < 1000; ++i) {
      if (link->status().phase == phase) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
  }
};

}  // namespace

TEST_CASE("nothing happens until asked") {
  Rig rig;
  rig.open();
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  CHECK(rig.link->status().phase == Phase::Off);
  CHECK(rig.s.log().empty());
}

TEST_CASE("a missing adapter is said without starting the stack, and picked up once plugged in") {
  Rig rig;
  rig.s.adapter.state = AdapterState::Missing;
  rig.open();
  rig.link->connect();
  REQUIRE(rig.reaches(Phase::NoAdapter));
  CHECK(rig.s.log().empty());
  rig.s.with([](Shared& s) { s.adapter.state = AdapterState::NoAccess; });
  REQUIRE(rig.reaches(Phase::NoAccess));
  CHECK(rig.s.log().empty());
  rig.s.with([](Shared& s) { s.adapter.state = AdapterState::Ready; });
  REQUIRE(rig.reaches(Phase::Searching));
  CHECK(rig.s.log() == "start ");
}

TEST_CASE("missing firmware is said") {
  Rig rig;
  rig.s.firmware = false;
  rig.open();
  rig.link->connect();
  CHECK(rig.reaches(Phase::NoFirmware));
}

TEST_CASE("the first time it pairs, afterwards it looks for the console it knows") {
  Rig rig;
  rig.s.state.paired = false;
  rig.open();
  rig.link->connect();
  REQUIRE(rig.reaches(Phase::Pairing));
  CHECK(rig.s.log() == "start pair ");
  rig.s.with([](Shared& s) { s.state = {true, true, 5}; });
  REQUIRE(rig.reaches(Phase::Connected));
  CHECK(rig.link->status().interval_ms == 5);
  rig.s.with([](Shared& s) { s.state.ready = false; });
  CHECK(rig.reaches(Phase::Searching));
}

TEST_CASE("a start that fails says why and is not repeated by itself") {
  Rig rig;
  rig.s.start_error = "did not answer";
  rig.open();
  rig.link->connect();
  REQUIRE(rig.reaches(Phase::Failed));
  CHECK(rig.link->status().error == "did not answer");
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  CHECK(rig.s.log() == "start ");
  rig.s.with([](Shared& s) { s.start_error.clear(); });
  rig.link->connect();
  CHECK(rig.reaches(Phase::Searching));
}

TEST_CASE("inputs only go to a console that is there") {
  Rig rig;
  rig.open();
  ConsoleInput in;
  in.buttons = S2C_BTN_A;
  rig.link->submit(in);
  rig.link->connect();
  REQUIRE(rig.reaches(Phase::Searching));
  rig.link->submit(in);
  CHECK(rig.s.with([](Shared& s) { return s.inputs.empty(); }));
  rig.s.with([](Shared& s) { s.state.ready = true; });
  REQUIRE(rig.reaches(Phase::Connected));
  rig.link->submit(in);
  CHECK(rig.s.with([](Shared& s) { return s.inputs.size(); }) == 1);
}

TEST_CASE("unplugging the adapter ends the vibration and the connection") {
  Rig rig;
  rig.s.state.ready = true;
  rig.s.rumble = {0.5f, 0.5f};
  rig.open();
  rig.link->connect();
  REQUIRE(rig.reaches(Phase::Connected));
  for (int i = 0; i < 1000 && rig.s.with([](Shared& s) { return s.felt.empty(); }); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  rig.s.with([](Shared& s) { s.adapter.state = AdapterState::Missing; });
  REQUIRE(rig.reaches(Phase::NoAdapter));
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  rig.s.with([](Shared& s) {
    REQUIRE(s.felt.size() >= 2);
    CHECK(s.felt.front().left == 0.5f);
    CHECK(s.felt.back().left == 0);
  });
  CHECK(rig.s.log() == "start stop ");
}

TEST_CASE("disconnect stops, wake wakes, and closing the app stops the stack once") {
  Rig rig;
  rig.open();
  rig.link->wake();
  REQUIRE(rig.reaches(Phase::Searching));
  rig.link->disconnect();
  REQUIRE(rig.reaches(Phase::Off));
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  CHECK(rig.s.log() == "start wake stop ");
  rig.link->connect();
  REQUIRE(rig.reaches(Phase::Searching));
  rig.link.reset();
  CHECK(rig.s.log() == "start wake stop start stop ");
}

TEST_CASE("waking with no console paired leaves the pairing alone") {
  Rig rig;
  rig.s.state.paired = false;
  rig.open();
  rig.link->wake();
  REQUIRE(rig.reaches(Phase::Pairing));
  rig.link->wake();
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  CHECK(rig.link->status().phase == Phase::Pairing);
  CHECK(rig.s.log() == "start pair ");
}

TEST_CASE("choosing the other console stops the first before the second starts, and pairs it if it is new") {
  Rig rig;
  rig.s.state = {true, true, 5};
  rig.old.state.paired = false;
  rig.open();
  rig.link->connect();
  REQUIRE(rig.reaches(Phase::Connected));
  rig.link->use(ConsoleModel::Switch);
  REQUIRE(rig.reaches(Phase::Pairing));
  CHECK_FALSE(rig.link->status().paired);
  CHECK(rig.s.log() == "start stop ");
  CHECK(rig.old.log() == "start pair ");
  rig.old.with([](Shared& s) { s.state = {true, true, 0}; });
  REQUIRE(rig.reaches(Phase::Connected));
  ConsoleInput in;
  in.buttons = S2C_BTN_A;
  rig.link->submit(in);
  CHECK(rig.old.with([](Shared& s) { return s.inputs.size(); }) == 1);
  CHECK(rig.s.with([](Shared& s) { return s.inputs.empty(); }));
  rig.link->use(ConsoleModel::Switch2);
  REQUIRE(rig.reaches(Phase::Searching));
  CHECK(rig.old.log() == "start pair stop ");
}

TEST_CASE("choosing a console while disconnected starts nothing, and choosing after a failure tries the new one") {
  Rig rig;
  rig.open();
  rig.link->use(ConsoleModel::Switch);
  rig.link->use(ConsoleModel::Switch);
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  CHECK(rig.link->status().phase == Phase::Off);
  CHECK(rig.old.log().empty());
  rig.old.with([](Shared& s) { s.start_error = "no"; });
  rig.link->connect();
  REQUIRE(rig.reaches(Phase::Failed));
  CHECK(rig.s.log().empty());
  rig.link->use(ConsoleModel::Switch2);
  CHECK(rig.reaches(Phase::Searching));
  CHECK(rig.s.log() == "start ");
}

TEST_CASE("firmware is found under either name, and not when half of it is missing") {
  const fs::path root = fs::temp_directory_path() / "switchine-firmware";
  fs::remove_all(root);
  fs::create_directories(root / "a");
  fs::create_directories(root / "b");
  std::ofstream(root / "a" / "rtl8761bu_fw.bin") << "x";
  CHECK_FALSE(prepare_firmware({root / "none", root / "a"}, root / "out"));
  std::ofstream(root / "b" / "rtl8761bu_fw.bin") << "fw";
  std::ofstream(root / "b" / "rtl8761bu_config.bin") << "cfg";
  CHECK(prepare_firmware({root / "a", root / "b"}, root / "out"));
  CHECK(fs::file_size(root / "out" / "rtl8761bu_fw") == 2);
  CHECK(prepare_firmware({}, root / "out"));
  fs::remove_all(root);
}
