#pragma once
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <glm/glm.hpp>

namespace ac {
// Attitude indicator in a square of -1..1 (y down).
// fill(a, b, c, colour, layer) draws a triangle; label(pos, text, layer) writes centred text.
template <class Fill, class Label>
void drawAttitude(double pitchDeg, double roll, Fill fill, Label label) {
    using P = glm::vec2;
    auto poly = [&](std::vector<P> p, glm::vec3 col, int layer) { // clipped to the instrument window
        for (int edge = 0; edge < 4 && !p.empty(); ++edge) {
            const int axis = edge / 2;
            const float sign = edge % 2 ? -1.f : 1.f;
            std::vector<P> out;
            for (size_t i = 0; i < p.size(); ++i) {
                const P a = p[i], b = p[(i + 1) % p.size()];
                const float da = 1.f - sign * a[axis], db = 1.f - sign * b[axis];
                if (da >= 0) out.push_back(a);
                if ((da >= 0) != (db >= 0)) out.push_back(a + (b - a) * (da / (da - db)));
            }
            p = out;
        }
        for (size_t i = 1; i + 1 < p.size(); ++i) fill(p[0], p[i], p[i + 1], col, layer);
    };
    const P d(float(std::cos(roll)), float(-std::sin(roll))), n(-d.y, d.x); // along and below the horizon
    const float per = 1.f / 28.f, shift = float(pitchDeg) * per;
    auto at = [&](float u, float v) { return d * u + n * (v + shift); };
    auto bar = [&](float u0, float v0, float u1, float v1, glm::vec3 col, int layer) {
        poly({at(u0, v0), at(u1, v0), at(u1, v1), at(u0, v1)}, col, layer);
    };
    for (int i = 0; i < 6; ++i) { // graded sky and earth
        const float lo = i * .28f, hi = i == 5 ? 12.f : lo + .28f, t = i / 5.f;
        bar(-6, -hi, 6, -lo, glm::mix(glm::vec3(.38f, .68f, .95f), glm::vec3(.03f, .2f, .55f), t), 0);
        bar(-6, lo, 6, hi, glm::mix(glm::vec3(.6f, .38f, .18f), glm::vec3(.24f, .13f, .05f), t), 0);
    }
    bar(-6, -.012f, 6, .012f, glm::vec3(1), 1);
    for (int half = -36; half <= 36; ++half) { // pitch ladder every 2.5 degrees
        const float deg = half * 2.5f, v = -deg * per, screen = v + shift;
        if (half == 0 || std::abs(screen) > .6f) continue;
        const bool ten = half % 4 == 0;
        const float w = ten ? .34f : (half % 2 == 0 ? .18f : .08f);
        bar(-w, v - .008f, w, v + .008f, glm::vec3(1), 1);
        if (ten)
            for (float side : {-1.f, 1.f}) label(at(side * (w + .14f), v), std::to_string(int(std::abs(deg))), 1);
    }
    auto polar = [](double a, float r) { return P(float(std::sin(a)) * r, float(-std::cos(a)) * r); };
    for (int deg : {-60, -45, -30, -20, -10, 0, 10, 20, 30, 45, 60}) { // fixed bank scale
        const double a = deg * 3.14159265 / 180;
        const float inner = deg % 30 == 0 ? .76f : .81f;
        poly({polar(a - .012, inner), polar(a + .012, inner), polar(a + .009, .9f), polar(a - .009, .9f)}, glm::vec3(1), 2);
    }
    poly({polar(-roll, .75f), polar(-roll - .075, .62f), polar(-roll + .075, .62f)}, {1, .85f, .05f}, 3); // bank pointer
    auto box = [&](float x0, float y0, float x1, float y1) { // black-edged yellow aircraft symbol
        poly({{x0 - .022f, y0 - .022f}, {x1 + .022f, y0 - .022f}, {x1 + .022f, y1 + .022f}, {x0 - .022f, y1 + .022f}}, glm::vec3(0), 4);
        poly({{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, {1, .83f, .02f}, 5);
    };
    box(-.68f, -.028f, -.26f, .028f);
    box(-.31f, .02f, -.26f, .15f);
    box(.26f, -.028f, .68f, .028f);
    box(.26f, .02f, .31f, .15f);
    box(-.035f, -.035f, .035f, .035f);
    for (float x : {-1.f, 1.f}) // rounded window corners
        for (float y : {-1.f, 1.f})
            for (int i = 0; i < 5; ++i) {
                const float a = i * .314159f, b = a + .314159f, r = .22f;
                poly({{x, y}, {x * (1 - r + r * std::sin(a)), y * (1 - r + r * std::cos(a))},
                      {x * (1 - r + r * std::sin(b)), y * (1 - r + r * std::cos(b))}}, glm::vec3(.015f), 6);
            }
}
}
