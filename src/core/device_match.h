#pragma once

#include <string>
#include <vector>

namespace switchine {

/// The sound input that belongs to a capture card, by name: -1 when none looks
/// like it, so that a microphone is never played by mistake.
int match_audio(const std::string& camera, const std::vector<std::string>& inputs);

/// The camera most likely to be a capture card, -1 when there is none.
int match_capture_card(const std::vector<std::string>& cameras);

}  // namespace switchine
