#include "device_match.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>

namespace switchine {
namespace {

std::vector<std::string> words(const std::string& text) {
  std::vector<std::string> out(1);
  for (const unsigned char c : text) {
    if (std::isalnum(c)) out.back().push_back(static_cast<char>(std::tolower(c)));
    else if (!out.back().empty()) out.emplace_back();
  }
  if (out.back().empty()) out.pop_back();
  return out;
}

bool has_any(const std::vector<std::string>& in, std::initializer_list<const char*> wanted) {
  return std::any_of(wanted.begin(), wanted.end(),
      [&](const char* w) { return std::find(in.begin(), in.end(), w) != in.end(); });
}

bool looks_like_card(const std::vector<std::string>& name) {
  return has_any(name, {"capture", "hdmi", "uvc", "cam", "ms2109", "ms2130", "ms2131", "macrosilicon", "elgato", "avermedia"})
      || (has_any(name, {"usb", "usb3"}) && has_any(name, {"video", "digital"}));
}

}  // namespace

int match_audio(const std::string& camera, const std::vector<std::string>& inputs) {
  const auto camera_words = words(camera);
  int best = -1;
  int best_score = 0;
  for (int i = 0; i < static_cast<int>(inputs.size()); ++i) {
    const auto name = words(inputs[i]);
    if (has_any(name, {"monitor"})) continue;  // what the speakers play, not an input
    int score = 0;
    for (const auto& word : camera_words) {
      // Words any device may have in its name prove nothing.
      if (word.size() < 3 || has_any({word}, {"usb", "usb3", "video", "audio", "device", "digital", "camera", "webcam"})) continue;
      if (std::find(name.begin(), name.end(), word) != name.end()) score += 3;
    }
    const bool card = looks_like_card(camera_words);
    if (card && has_any(name, {"hdmi", "capture", "ms2109", "ms2130", "ms2131", "macrosilicon"})) score += 2;
    // The common cards: "USB Video" with "USB Digital Audio" or "Digital Audio Interface".
    if (card && has_any(name, {"digital"}) && has_any(name, {"usb", "usb3", "interface"})) score += 1;
    if (score > best_score) {
      best = i;
      best_score = score;
    }
  }
  return best;
}

int match_capture_card(const std::vector<std::string>& cameras) {
  for (int i = 0; i < static_cast<int>(cameras.size()); ++i) {
    const auto name = words(cameras[i]);
    if (looks_like_card(name) && !has_any(name, {"integrated", "facetime", "webcam"})) return i;
  }
  return cameras.empty() ? -1 : 0;
}

}  // namespace switchine
