#include "video_mode.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace switchine {

int choose_mode(const std::vector<VideoMode>& modes) {
  int best = -1;
  std::tuple<bool, int, long, bool, float> best_rank;
  for (int i = 0; i < static_cast<int>(modes.size()); ++i) {
    const VideoMode& m = modes[i];
    if (m.width <= 0 || m.height <= 0) continue;
    const long area = static_cast<long>(m.width) * m.height;
    const bool raw = m.kind == PixelKind::Raw;
    // Past 1080p, decoding JPEG takes longer than a frame lasts.
    const bool playable = raw || area <= 1920L * 1088;
    // 50, 59.94 and 60 are alike; above, the console has no more to give.
    const int smooth = m.fps >= 49 ? 2 : m.fps >= 24 ? 1 : 0;
    const std::tuple rank{playable, smooth, area, raw, std::min(m.fps, 60.5f)};
    if (best < 0 || rank > best_rank) {
      best = i;
      best_rank = rank;
    }
  }
  return best;
}

std::string describe(const VideoMode& m) {
  return std::to_string(m.width) + "x" + std::to_string(m.height) + " " + std::to_string(std::lround(m.fps)) + " fps"
      + (m.kind == PixelKind::Mjpeg ? " MJPEG" : "");
}

}  // namespace switchine
