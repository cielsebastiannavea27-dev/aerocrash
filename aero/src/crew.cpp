#include "crew.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif
namespace ac {
void Crew::load(const std::string& folder) {
    dir = folder;
    std::ifstream in(folder + "lines.txt");
    for (std::string row; std::getline(in, row);) {
        std::stringstream s(row);
        std::string id, event, side, mood, text;
        if (std::getline(s, id, '|') && std::getline(s, event, '|') && std::getline(s, side, '|') && std::getline(s, mood, '|') && std::getline(s, text))
            lines.push_back({std::atoi(id.c_str()), std::atoi(side.c_str()), event, mood, text});
    }
}
void Crew::silence() {
    queue.clear();
    wait = 0;
#ifdef _WIN32
    PlaySoundA(nullptr, nullptr, 0);
#endif
}
void Crew::talk(const std::string& event, bool interrupt) {
    if (interrupt) silence(); // pilots cut each other off when things go wrong
    else if (!queue.empty() || wait > 0) return;
    for (int side = 0; side < 2; ++side) {
        std::vector<int> fresh, all;
        for (int i = 0; i < int(lines.size()); ++i)
            if (lines[i].event == event && lines[i].side == side) {
                all.push_back(i);
                if (std::find(used.begin(), used.end(), i) == used.end()) fresh.push_back(i);
            }
        if (fresh.empty()) fresh = all;
        if (fresh.empty()) continue;
        const int pick = fresh[std::rand() % fresh.size()];
        used.push_back(pick);
        if (used.size() > 24) used.erase(used.begin());
        queue.push_back(pick);
    }
}
// Plays a clip through a cockpit-microphone filter and returns how long it lasts.
static double play(const std::string& path, const std::string& mood) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return 0;
    static std::vector<char> wav;
#ifdef _WIN32
    PlaySoundA(nullptr, nullptr, 0); // release the buffer before replacing it
#endif
    wav.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (wav.size() < 46) return 0;
    std::uint32_t rate = 22050;
    std::memcpy(&rate, wav.data() + 24, 4);
    const float gain = mood == "panic" ? 3.2f : mood == "worried" ? 1.9f : 1.3f;
    float low = 0, slow = 0;
    for (size_t i = 44; i + 1 < wav.size(); i += 2) {
        std::int16_t v;
        std::memcpy(&v, wav.data() + i, 2);
        low += .62f * (v / 32768.f - low);  // cut the highs
        slow += .09f * (low - slow);        // cut the lows
        const float hiss = (std::rand() % 2001 - 1000) / 1000.f * .012f;
        v = std::int16_t(std::tanh((low - slow) * gain + hiss) * 30000);
        std::memcpy(wav.data() + i, &v, 2);
    }
#ifdef _WIN32
    PlaySoundA(wav.data(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
#endif
    return (wav.size() - 44) / 2.0 / std::max<std::uint32_t>(rate, 8000);
}
const CrewLine* Crew::update(double dt) {
    wait -= dt;
    if (wait > 0 || queue.empty()) return nullptr;
    const CrewLine& line = lines[queue.front()];
    queue.erase(queue.begin());
    const double length = play(dir + std::to_string(line.id) + ".wav", line.mood);
    const double pause = line.mood == "panic" ? .05 : .25 + (std::rand() % 60) / 100.0; // breathing room
    wait = (length > 0 ? length : 1.0 + line.text.size() * .06) + pause;
    return &line;
}
}
