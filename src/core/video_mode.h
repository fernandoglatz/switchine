#pragma once

#include <string>
#include <vector>

namespace switchine {

enum class PixelKind { Raw, Mjpeg };

struct VideoMode {
  int width = 0, height = 0;
  float fps = 0;
  PixelKind kind = PixelKind::Raw;
};

/// The best mode to play in, -1 when there is none: smooth first, then sharp,
/// then uncompressed.
int choose_mode(const std::vector<VideoMode>& modes);

/// "1920x1080 60 fps", with "MJPEG" when compressed. Also how a mode is saved.
std::string describe(const VideoMode& mode);

}  // namespace switchine
