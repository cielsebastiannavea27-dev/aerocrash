#pragma once
#include <atomic>
#include <string>
#include <vector>
namespace ac {
// Synthesised sound: engines, wind, explosions and a warning tone.
struct Audio {
    std::atomic<float> engine{0}, wind{0}, boom{0}, siren{0}, scrape{0}, bell{0}, horn{0};
    std::atomic<int> request{-1};
    std::atomic<bool> cockpit{false}; // CVR playback ambience
    std::vector<float> clips[7]; // stall pullup sink terrain bank overspeed master
    std::vector<float> crashes[7]; // 0-3 heavy impacts, 4-6 smaller ones
    void load(const std::string& folder); // call while stopped
    bool start();
    void stop();
    void* device = nullptr;
};
}
