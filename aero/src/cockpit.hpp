#pragma once
#include <cstdio>
#include <string>
#include "ui.hpp"
#include "attitude.hpp"

namespace ac {
// Flight deck built in metres around the captain's eye (+x forward, +y up, +z right).
inline std::vector<Vertex> buildCockpit(const Spec& sp, const State& s, const Controls& c, bool gearDown) {
    std::vector<Vertex> v;
    auto quad = [&](V3 a, V3 b, V3 d, V3 e, glm::vec3 col) {
        for (const V3& p : {a, b, d, a, d, e}) v.push_back({glm::vec3(p), col, {1, 0}});
    };
    auto box = [&](V3 at, V3 h, glm::vec3 col, Q rot = Q(1, 0, 0, 0)) {
        V3 p[8];
        for (int i = 0; i < 8; ++i) p[i] = at + rot * (h * V3(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1));
        const int f[6][4] = {{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};
        const float shade[6] = {1.0f, .5f, .45f, 1.15f, .75f, .8f};
        for (int i = 0; i < 6; ++i) quad(p[f[i][0]], p[f[i][1]], p[f[i][2]], p[f[i][3]], col * shade[i]);
    };
    const std::string type = sp.id;
    const glm::vec3 trim = sp.airbus ? glm::vec3(.27f, .34f, .42f) : type == "b788" ? glm::vec3(.17f, .18f, .2f) : type == "atr42" ? glm::vec3(.3f, .36f, .38f)
                         : type == "crj900" ? glm::vec3(.24f, .25f, .27f) : type == "b744" ? glm::vec3(.4f, .38f, .34f) : glm::vec3(.36f, .33f, .28f);
    const glm::vec3 dark(.07f, .07f, .08f), black(.01f, .012f, .02f), green(.2f, 1, .35f), white(.9f), cyan(.2f, .85f, 1);
    const double mid = 0.53; // aircraft centreline
    // shell: window posts, frame, overhead panel, side walls, floor, seats
    box({.95, .09, mid}, {.02, .34, .02}, dark);
    for (double side : {-1.0, 1.0}) {
        box({.9, .09, mid + side * 1.08}, {.02, .36, .035}, trim, glm::angleAxis(side * .18, V3(1, 0, 0)));
        box({.4, -.75, mid + side * 1.45}, {.9, .5, .04}, trim);
        box({.35, .12, mid + side * 1.3}, {.03, .34, .03}, dark);
        box({-.05, -.72, mid + side * .53}, {.22, .06, .22}, {.08f, .1f, .16f});
    }
    box({.93, .45, mid}, {.06, .045, 1.25}, trim);
    box({.45, .58, mid}, {.45, .03, .6}, dark);
    for (int i = 0; i < 40; ++i)
        box({.2 + (i / 8) * .12, .545, mid - .45 + (i % 8) * .128}, {.022, .008, .022}, i % 5 ? white * .6f : glm::vec3(.9f, .6f, .1f));
    box({.4, -1.28, mid}, {1, .03, 1.5}, dark);
    // glareshield, autopilot panel and main instrument panel
    box({.87, -.235, mid}, {.14, .018, 1.12}, dark);
    box({.75, -.27, mid}, {.015, .024, .42}, trim);
    for (int i = 0; i < 11; ++i) box({.73, -.27, mid - .35 + i * .07}, {.008, .01, .012}, i % 3 ? white : cyan);
    box({.84, -.45, mid}, {.02, .19, 1.15}, trim);
    // screens: u,v are 0..100 from the top-left of each display
    auto screen = [&](double z) { quad({.815, -.3, z}, {.815, -.3, z + .25}, {.815, -.53, z + .25}, {.815, -.53, z}, black); };
    auto at = [&](double z, double u, double w) { return V3(.813, -.3 - w * .0023, z + u * .0025); };
    auto line = [&](double z, double u0, double w0, double u1, double w1, glm::vec3 col) {
        quad(at(z, u0, w0), at(z, u1, w0), at(z, u1, w1), at(z, u0, w1), col);
    };
    auto text = [&](double z, double u, double w, std::string str, double size, glm::vec3 col) {
        if (fontReady) {
            const double k = size * 10.5 / 32.0;
            double pen = u;
            for (const char ch : str) {
                if (ch < 32 || ch > 126) continue;
                for (const auto& g : glyphRuns[ch - 32]) {
                    auto pt = [&](double x, double y) { return at(z, pen + x * k, w + size * 7.5 + y * k) - V3(.001, 0, 0); };
                    quad(pt(g.x, g.y), pt(g.z, g.y), pt(g.z, g.w), pt(g.x, g.w), col);
                }
                pen += glyphStep[ch - 32] * k;
            }
            return;
        }
        static char buf[20000];
        const int n = stb_easy_font_print(0, 0, str.data(), nullptr, buf, sizeof buf);
        for (int q = 0; q < n; ++q) {
            V3 p[4];
            for (int i = 0; i < 4; ++i) {
                const float* f = reinterpret_cast<const float*>(buf + (q * 4 + i) * 16);
                p[i] = at(z, u + f[0] * size, w + f[1] * size) - V3(.001, 0, 0);
            }
            quad(p[0], p[1], p[2], p[3], col);
        }
    };
    auto num = [](const char* f, double x) { char b[32]; std::snprintf(b, sizeof b, f, x); return std::string(b); };
    const V3 nose = s.att * V3(1, 0, 0), right = s.att * V3(0, 0, 1), up = s.att * V3(0, 1, 0);
    const double pitch = std::asin(std::clamp(nose.y, -1.0, 1.0)) * 180 / PI, roll = std::atan2(-right.y, up.y);
    const double kt = glm::length(s.vel) * 1.94384, alt = s.pos.y * 3.28084;
    const double hdg = std::fmod(std::atan2(nose.z, nose.x) * 180 / PI + 450, 360.0);
    for (double z : {-.17, mid * 2 - .08}) { // primary flight displays
        screen(z);
        // each layer sits a fraction closer to the eye so nothing flickers
        auto adi = [&](glm::vec2 p, int layer) { return at(z, 50 + p.x * 27, 46 + p.y * 29.3) - V3(layer * .0003, 0, 0); };
        drawAttitude(pitch, roll,
            [&](glm::vec2 p0, glm::vec2 p1, glm::vec2 p2, glm::vec3 col, int layer) {
                quad(adi(p0, layer), adi(p1, layer), adi(p2, layer), adi(p2, layer), col);
            },
            [&](glm::vec2 p, const std::string& str, int) {
                if (std::abs(p.x) < .85f && std::abs(p.y) < .7f)
                    text(z, 50 + p.x * 27 - str.size() * 1.3, 44.5 + p.y * 29.3, str, .42, white);
            });
        text(z, 2, 45, num("%.0f", kt), .9, white);
        text(z, 79, 45, num("%.0f", alt), .75, white);
        text(z, 38, 96, num("HDG %03.0f", hdg), .5, green);
        text(z, 79, 70, num("%+.0f", s.vel.y * 196.85), .6, green);
    }
    screen(.11); // navigation display
    text(.11, 6, 6, num("GS %.0f", kt) + num("   HDG %03.0f", hdg), .7, white);
    line(.11, 49, 25, 51, 80, {.9f, .2f, .9f});
    line(.11, 42, 78, 58, 81, white);
    text(.11, 30, 88, gearDown ? "GEAR DOWN" : "GEAR UP", .8, gearDown ? green : white);
    screen(.41); // engine display
    text(.41, 6, 4, sp.prop ? "TORQUE %" : "N1 %", .8, cyan);
    for (int i = 0; i < sp.engines; ++i) {
        const double u = 8 + i * (86.0 / sp.engines), rpm = 22 + c.throttle * 78;
        line(.41, u, 70 - rpm * .5, u + 14, 70, green * .7f);
        text(.41, u, 75, num("%.0f", rpm), .65, white);
    }
    text(.41, 6, 90, num("FLAPS %.0f%%", c.flaps * 100), .7, white);
    // pedestal with one thrust lever per engine
    box({.45, -.72, mid}, {.32, .13, .17}, trim * .8f);
    for (int i = 0; i < sp.engines; ++i) {
        const double z = mid + (i - (sp.engines - 1) / 2.0) * .065;
        const Q tilt = glm::angleAxis(.6 - c.throttle * 1.1, V3(0, 0, 1));
        const V3 pivot(.45, -.6, z), tip = pivot + tilt * V3(0, .16, 0);
        box(pivot + tilt * V3(0, .08, 0), {.012, .08, .009}, white * .55f, tilt);
        box(tip, {.022, .02, .028}, white * .85f, tilt);
    }
    // type-specific equipment
    auto gauge = [&](double z, double y, double r, double value) {
        for (int i = 0; i < 16; ++i) {
            const double a = i * PI / 8, b = a + PI / 8;
            quad({.812, y, z}, {.812, y + r * std::sin(a), z + r * std::cos(a)}, {.812, y + r * std::sin(b), z + r * std::cos(b)}, {.812, y, z}, black);
            box({.81, y + r * std::sin(a), z + r * std::cos(a)}, {.002, .004, .004}, white);
        }
        const double a = 3.6 - value * 4.2;
        box({.808, y + r * .4 * std::sin(a), z + r * .4 * std::cos(a)}, {.002, .003, r * .45}, white, glm::angleAxis(-a, V3(1, 0, 0)));
    };
    if (type == "b752" || type == "atr42")
        for (int i = 0; i < 3; ++i) gauge(.75 + i * .09, -.36, .038, i == 0 ? kt / 400 : (i == 1 ? std::fmod(alt, 1000.0) / 1000 : c.throttle));
    if (type == "b788") // head-up display combiners
        for (double z : {0.0, mid * 2}) {
            for (double e : {-.11, .11}) box({.55, -.02, z + e}, {.004, .09, .004}, dark);
            box({.55, .07, z}, {.004, .004, .11}, dark);
            box({.55, -.11, z}, {.004, .004, .11}, dark);
            box({.55, -.02 - std::clamp(pitch, -15.0, 15.0) * .004, z}, {.002, .0015, .06}, green, glm::angleAxis(roll, V3(1, 0, 0)));
        }
    if (type == "b773" || type == "b744" || type == "a380" || type == "a333" || type == "b788") { // lower centre display
        quad({.79, -.555, .42}, {.79, -.555, .64}, {.72, -.6, .64}, {.72, -.6, .42}, black);
        for (int i = 0; i < 5; ++i) box({.75, -.577, .46 + i * .033}, {.008, .001, .012}, i % 2 ? green : cyan);
    }
    if (type == "a380")
        for (double z : {.27, .79}) // keyboard and cursor units
            for (int i = 0; i < 30; ++i) box({.55 + (i / 6) * .022, -.585, z - .06 + (i % 6) * .024}, {.008, .006, .009}, white * .7f);
    if (type == "atr42")
        for (int i = 0; i < 2; ++i) { // condition levers
            box({.62, -.55, mid - .11 + i * .22}, {.008, .05, .008}, white * .5f);
            box({.62, -.49, mid - .11 + i * .22}, {.018, .018, .022}, {.2f, .45f, .9f});
        }
    if (type == "b744") // fire handles for four engines
        for (int i = 0; i < 4; ++i) box({.55, .53, mid - .18 + i * .12}, {.03, .012, .035}, {.8f, .1f, .08f});
    // flight controls: Airbus has side-sticks and tables, the others have yokes
    for (double z : {0.0, mid * 2}) {
        const Q move = glm::angleAxis(c.elevator * .25, V3(0, 0, 1)) * glm::angleAxis(c.aileron * .35, V3(1, 0, 0));
        if (sp.airbus) {
            const double side = z < mid ? -.42 : .42;
            box({.32, -.56, z + side}, {.14, .04, .09}, dark);
            box(V3(.32, -.52, z + side) + move * V3(0, .09, 0), {.025, .09, .025}, dark * 2.f, move);
            box({.66, -.6, z}, {.13, .012, .2}, trim * 1.2f); // tray table
        } else {
            const V3 base(.55 - c.elevator * .06, -.9, z), hub = base + V3(0, .34, 0);
            box(base + V3(0, .16, 0), {.03, .2, .03}, dark);
            const Q wheel = glm::angleAxis(c.aileron * 1.0, V3(1, 0, 0));
            box(hub, {.025, .022, .17}, dark, wheel);
            for (double g : {-.17, .17}) box(hub + wheel * V3(0, .05, g), {.022, .075, .022}, dark * 1.6f, wheel);
        }
    }
    return v;
}
}
