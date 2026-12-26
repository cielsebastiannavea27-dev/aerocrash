#pragma once
#include <cstdio>
#include <cstring>
#include <string>
#include "ui.hpp"

namespace ac {
// Simulated occupants: 0 empty, 1 survived, 2 injured, 3 dead.
struct Seat { int deck, row, col; char state; };
struct Manifest {
    std::vector<Seat> seats;
    std::vector<std::string> injuries;
    int rows[2]{}, count[4]{};
    std::string layout[2];
    void build(const std::string& id, double sink, double speed, bool fire) {
        struct L { const char* id; int r0; const char* a; int r1; const char* b; };
        const L all[] = {{"b738", 31, "3-3", 0, ""}, {"a320", 30, "3-3", 0, ""}, {"b773", 50, "3-4-3", 0, ""}, {"b744", 40, "3-4-3", 12, "3-3"},
                         {"a380", 44, "3-4-3", 34, "2-4-2"}, {"atr42", 12, "2-2", 0, ""}, {"b788", 34, "3-3-3", 0, ""},
                         {"a333", 37, "2-4-2", 0, ""}, {"b752", 36, "3-3", 0, ""}, {"crj900", 22, "2-2", 0, ""}};
        seats.clear(); injuries.clear();
        std::fill(std::begin(count), std::end(count), 0);
        const L* l = &all[0];
        for (const L& c : all) if (id == c.id) l = &c;
        rows[0] = l->r0; rows[1] = l->r1; layout[0] = l->a; layout[1] = l->b;
        const char* hurt[] = {"broken leg", "concussion", "whiplash", "burns to arms", "smoke inhalation", "fractured ribs",
                              "spinal compression", "cuts and bruises", "broken arm", "pelvic fracture"};
        const double severity = std::clamp((sink - 3) / 30 + (speed - 70) / 400 + (fire ? .08 : 0), 0.0, 1.0);
        auto occupant = [&](int deck, int row, int col, bool crew, const std::string& label) {
            double risk = severity * Effects::rnd(.6, 1.4);
            const double along = rows[deck] ? double(row) / rows[deck] : 0;
            if (crew || along < .12) risk *= 1.3;
            else if (along > .75) risk *= .75;
            const bool group = (row / 4 + col / 3 + deck) % 4 != 0; // families and tour groups sit together
            char state = crew || Effects::rnd(0, 1) < (group ? .9 : .4) ? 1 : 0;
            if (state) {
                const double roll = Effects::rnd(0, 1);
                if (roll < risk * risk) state = 3;
                else if (roll < std::min(1.0, risk * 1.5 + .02)) {
                    state = 2;
                    injuries.push_back(label + ": " + hurt[std::rand() % 10]);
                }
            }
            seats.push_back({deck, row, col, state});
            ++count[int(state)];
        };
        occupant(0, -1, 0, true, "Captain");
        occupant(0, -1, 1, true, "First officer");
        for (int d = 0; d < 2; ++d)
            for (int row = 0; row < rows[d]; ++row) {
                int col = 0;
                for (char ch : layout[d]) {
                    if (ch == '-') { ++col; continue; }
                    for (int i = 0; i < ch - '0'; ++i, ++col)
                        occupant(d, row, col, false, (d ? "U" : "") + std::to_string(row + 1) + char('A' + col));
                }
            }
    }
    void draw(UI& ui, float x, float y) const {
        ui.box(x, y, 960, 470, {.02f, .03f, .06f}, .95f);
        ui.text(x + 15, y + 10, "FLIGHT DATA RECORDER - occupant survival map", 2);
        char line[160];
        std::snprintf(line, sizeof line, "SURVIVED %d    INJURED %d    DEAD %d    EMPTY %d", count[1], count[2], count[3], count[0]);
        ui.text(x + 15, y + 36, line, 1.7f);
        const glm::vec3 colours[] = {{.4f, .4f, .43f}, {.1f, .85f, .25f}, {1, .85f, .05f}, {.9f, .1f, .08f}};
        const float cw = std::min(15.f, 640.f / std::max(rows[0], 1)), left = x + 100;
        float top = y + 70;
        for (int d = 1; d >= 0; --d) {
            if (!rows[d]) continue;
            const float height = layout[d].size() > 3 ? 150.f : 105.f, len = cw * rows[d] + 90;
            ui.text(x + 12, top + height / 2, d ? "UPPER" : "MAIN", 1.4f);
            const float start = d ? left + 50 : left; // the upper deck sits over the forward fuselage
            ui.quad({{start - 45, top + height / 2 - 12}, {start, top}, {start, top + height}, {start - 45, top + height / 2 + 12}}, {.2f, .24f, .3f}, 1);
            ui.box(start, top, len, height, {.2f, .24f, .3f}, 1);
            ui.quad({{start + len, top}, {start + len + 55, top + height / 2 - 5}, {start + len + 55, top + height / 2 + 5}, {start + len, top + height}}, {.2f, .24f, .3f}, 1);
            for (const Seat& s : seats) {
                if (s.deck != d) continue;
                int aisles = 0, cols = 0;
                for (char ch : layout[d]) {
                    if (ch == '-') continue;
                    if (s.col >= cols) { cols += ch - '0' + 1; ++aisles; }
                }
                const float sx = start + 30 + s.row * cw, sy = top + 6 + s.col * ((height - 12) / std::max<size_t>(1, layout[d].size() * 2 + 2));
                if (s.row < 0) ui.box(start - 24, top + height / 2 - 14 + s.col * 16, 12, 12, colours[int(s.state)], 1);
                else ui.box(sx, sy + 3, cw - 2, std::min(cw - 2, 9.f), colours[int(s.state)], 1);
            }
            top += height + 15;
        }
        const size_t shown = std::min<size_t>(injuries.size(), 18);
        for (size_t i = 0; i < shown; ++i)
            ui.text(x + 15 + (i % 3) * 310.f, y + 370 + (i / 3) * 14.f, injuries[i], 1.2f);
        if (injuries.size() > shown) ui.text(x + 15, y + 455, "+ " + std::to_string(injuries.size() - shown) + " more injured", 1.2f);
    }
};
inline const char* deckName(const std::string& id) {
    if (id == "b738") return "737NG deck: yokes, six flat screens, MCP";
    if (id == "b752") return "757 deck: yokes, CRTs, round standby gauges";
    if (id == "b744") return "747-400 deck: yokes, four levers, twin EICAS";
    if (id == "b773") return "777 deck: yokes, five large LCDs";
    if (id == "b788") return "787 deck: wide LCDs and dual HUDs";
    if (id == "a320") return "A320 deck: side-sticks, ECAM, tray tables";
    if (id == "a333") return "A330 deck: side-sticks, twin ECAM";
    if (id == "a380") return "A380 deck: side-sticks, eight screens, keyboards";
    if (id == "atr42") return "ATR deck: yokes, power and condition levers";
    return "CRJ deck: yokes, six screens, glareshield panel";
}
}
