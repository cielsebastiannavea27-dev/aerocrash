#pragma once
#include <string>
#include <vector>
namespace ac {
// Reads the transcript aloud with the speech voices built into Windows.
bool playVoices(const std::vector<std::string>& lines);
void stopVoices();
bool voicesPlaying();
}
