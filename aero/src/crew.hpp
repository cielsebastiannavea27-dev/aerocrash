#pragma once
#include <string>
#include <vector>
namespace ac {
struct CrewLine { int id, side; std::string event, mood, text; };
struct Crew { // randomized two-pilot exchanges with recorded-style audio
    std::vector<CrewLine> lines;
    std::vector<int> queue, used;
    double wait = 0;
    void load(const std::string& folder);
    void talk(const std::string& event, bool interrupt);
    void silence();
    const CrewLine* update(double dt); // returns the line that has just started
    std::string dir;
};
}
