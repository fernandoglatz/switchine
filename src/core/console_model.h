#pragma once

namespace switchine {

enum class ConsoleModel {
  Switch2,  ///< Bluetooth LE, as the Switch 2 Pro Controller
  Switch    ///< Bluetooth Classic, as the first Pro Controller
};
constexpr int kConsoleModels = 2;

constexpr const char* console_name(ConsoleModel model) {
  return model == ConsoleModel::Switch ? "Switch" : "Switch 2";
}

}  // namespace switchine
