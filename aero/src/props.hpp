#pragma once
#include <string>
#include "fracture.hpp"
#include "renderer_vertex.hpp"
#include "terrain.hpp"

namespace ac {
// Flat-shaded solid geometry: gear, vehicles, airport, traffic, helicopter, dummies.
struct Pen {
    std::vector<Vertex> v;
    V3 eye{0};
    void quad(V3 a, V3 b, V3 c, V3 d, glm::vec3 col) {
        for (const V3& p : {a, b, c, a, c, d}) v.push_back({glm::vec3(p - eye), col, {1, 0}});
    }
    void box(V3 at, V3 h, glm::vec3 col, Q rot = Q(1, 0, 0, 0)) {
        if (glm::distance(at, eye) > 3500) return;
        V3 p[8];
        for (int i = 0; i < 8; ++i) p[i] = at + rot * (h * V3(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1));
        const int f[6][4] = {{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};
        const float shade[6] = {.75f, .9f, .4f, 1.15f, .65f, .8f};
        for (int i = 0; i < 6; ++i) quad(p[f[i][0]], p[f[i][1]], p[f[i][2]], p[f[i][3]], col * shade[i]);
    }
    // cylinder along the local z axis (wheels, struts after rotation)
    void cyl(V3 at, double r, double half, glm::vec3 col, Q rot = Q(1, 0, 0, 0), double spin = 0) {
        for (int i = 0; i < 14; ++i) {
            const double a = spin + i * 2 * PI / 14, b = a + 2 * PI / 14;
            const V3 p(r * std::cos(a), r * std::sin(a), 0), q(r * std::cos(b), r * std::sin(b), 0), z(0, 0, half);
            const float s = .7f + .3f * float(std::max(0.0, std::sin(a - spin)));
            quad(at + rot * (p - z), at + rot * (q - z), at + rot * (q + z), at + rot * (p + z), col * s);
            for (double side : {-1.0, 1.0})
                quad(at + rot * (z * side), at + rot * (p + z * side), at + rot * (q + z * side), at + rot * (z * side),
                     i % 7 == 0 ? col * 2.5f : col * .9f);
        }
    }
    // smooth hull through cross-sections {x, centre height, half width, half height}
    void hull(V3 at, const Q& q, std::initializer_list<glm::dvec4> sections, glm::vec3 col) {
        std::vector<glm::dvec4> s(sections);
        auto point = [&](const glm::dvec4& c, int i) {
            const double a = i * PI / 8, u = std::cos(a), w = std::sin(a);
            return at + q * V3(c.x, c.y + c.w * std::copysign(std::pow(std::abs(w), .6), w), c.z * std::copysign(std::pow(std::abs(u), .6), u));
        };
        for (size_t k = 0; k + 1 < s.size(); ++k)
            for (int i = 0; i < 16; ++i) {
                const float shade = .72f + .35f * float(std::sin((i + .5) * PI / 8));
                quad(point(s[k], i), point(s[k + 1], i), point(s[k + 1], i + 1), point(s[k], i + 1), col * shade);
            }
    }
    void rod(V3 a, V3 b, double r, glm::vec3 col) {
        const V3 d = b - a;
        const double len = glm::length(d);
        if (len < 1e-3) return;
        const V3 axis = glm::cross(V3(0, 1, 0), d / len);
        const double ang = std::acos(std::clamp(d.y / len, -1.0, 1.0));
        const Q q = glm::length(axis) > 1e-6 ? glm::angleAxis(ang, glm::normalize(axis)) : Q(1, 0, 0, 0);
        box((a + b) * 0.5, V3(r, len / 2, r), col, q);
    }
};

// Retractable gear with oleo suspension, bogies, rolling wheels, doors and collapse.
inline void drawGear(Pen& pen, const std::string& id, const State& s, const LandingGear& gear, double ext, double spin) {
    if (ext <= 0.01) return;
    const double k = gear.k;
    const int perLeg = id == "b773" ? 6 : (id == "b744" || id == "a380" || id == "b788" || id == "a333" || id == "b752") ? 4 : 2;
    const double radius = id == "crj900" || id == "atr42" ? .42 : (perLeg == 2 ? .57 : .66);
    const glm::vec3 metal(.62f, .64f, .66f), chrome(.85f, .87f, .9f), tyre(.05f, .05f, .055f);
    auto world = [&](V3 p) { return s.pos + s.att * p; };
    auto leg = [&](int idx, V3 base, int wheels, double sideSign) {
        const V3 top(base.x, -1.3 * k, base.z);
        double drop = (base.y - top.y) * ext; // negative
        const V3 probe = world(base);
        const double squash = std::clamp(terrain.height(probe.x, probe.z) - probe.y, 0.0, 0.8 * k);
        V3 foot = top + V3(0, drop + squash + radius * ext + gear.bounce[idx], 0); // axle sits one wheel radius above the ground
        if (gear.broken[idx]) foot = top + V3(-1.6 * k, -0.7 * k, sideSign * 0.8 * k); // folded strut
        const V3 mid = glm::mix(top, foot, 0.55);
        pen.rod(world(top), world(mid), .2 * k, metal);                       // outer cylinder
        pen.rod(world(mid), world(foot), .12 * k, chrome);                    // oleo piston
        pen.rod(world(mid), world(mid + V3(-.55 * k, -.45 * k, 0)), .05, metal);  // torque links
        pen.rod(world(mid + V3(-.55 * k, -.45 * k, 0)), world(foot), .05, metal);
        pen.rod(world(top + V3(1.3 * k, 0, 0)), world(mid), .08 * k, metal);      // drag brace
        pen.box(world(top + V3(0, -.6 * k, sideSign * .55 * k)), V3(.6 * k, .7 * k, .04), {.82f, .83f, .85f}, s.att); // door
        const int axles = wheels / 2;
        const double pitch = radius * 2.15, len = (axles - 1) * pitch / 2;
        pen.rod(world(foot - V3(len + .1, 0, 0)), world(foot + V3(len + .1, 0, 0)), .1, metal); // bogie beam
        for (int a = 0; a < axles; ++a) {
            const V3 axle = foot + V3(a * pitch - len, 0, 0);
            pen.rod(world(axle - V3(0, 0, .55)), world(axle + V3(0, 0, .55)), .07, chrome);
            for (double z : {-.52, .52}) {
                pen.cyl(world(axle + V3(0, 0, z)), radius, .2, tyre, s.att, -spin);
                pen.cyl(world(axle + V3(0, 0, z)), radius * .5, .22, metal, s.att, -spin);
            }
        }
    };
    leg(0, gear.wheel(0), 2, 1);
    for (int i : {1, 2}) {
        const double side = i == 1 ? -1 : 1;
        leg(i, gear.wheel(i), perLeg, side);
        if (id == "a380" || id == "b744") // extra body gear
            leg(i, gear.wheel(i) + V3(-2.8 * k, 0, -side * 1.7 * k), id == "a380" ? 6 : 4, side);
    }
}

inline void simplePlane(Pen& pen, V3 at, double heading, double size, glm::vec3 tail) {
    const Q q = glm::angleAxis(-heading, V3(0, 1, 0));
    auto b = [&](V3 p, V3 h, glm::vec3 c) { pen.box(at + q * (p * size), h * size, c, q); };
    b({0, 0, 0}, {18, 1.7, 1.7}, {.92f, .93f, .95f});
    b({19, -.2, 0}, {1.4, 1, 1}, {.8f, .82f, .85f});
    for (double z : {-1.0, 1.0}) {
        for (int i = 0; i < 6; ++i)
            b({-1.0 - i * 1.3, -.6 + i * .12, z * (2.5 + i * 2.8)}, {2.8 - i * .35, .2, 1.4}, {.7f, .72f, .76f});
        b({1.5, -2, z * 5.5}, {1.9, 1, 1}, {.75f, .76f, .78f});
        b({-16, .5, z * 3.8}, {1.4, .15, 3}, {.7f, .72f, .76f});
    }
    b({-16, 4, 0}, {2, 3.2, .2}, tail);
}

struct Life {
    struct Dummy { V3 pos, vel, spin; Q rot{1, 0, 0, 0}; };
    struct Traffic { V3 pos; double heading; bool alive; };
    std::vector<Dummy> dummies;
    Traffic traffic[3];
    V3 heli{380, 1, 60};
    double time = 0, crashTime = 0, rotor = 0;
    std::vector<V3> walkers; V3 door{0}; int toLeave = 0, out = 0; double nextOut = 0;
    void evacuate(V3 from, int people) { if (toLeave || out) return; door = from; toLeave = people; }
    Life() { reset(); }
    void reset() {
        dummies.clear(); walkers.clear(); toLeave = out = 0;
        time = crashTime = 0;
        heli = {380, 1, 60};
        for (auto& t : traffic) t.alive = true;
        update(0, false, V3(0), V3(0));
    }
    void crash(V3 at, V3 vel) {
        for (int i = 0; i < 10; ++i)
            dummies.push_back({at + Effects::spray(3) + V3(0, 1, 0), vel * Effects::rnd(.2, .7) + Effects::spray(9), Effects::spray(6)});
    }
    void update(double dt, bool crashed, V3 site, V3) {
        time += dt;
        rotor += dt * 25;
        // airborne circuit, taxiing along the parallel taxiway, and an approach-and-land loop
        const double a = time * .05;
        if (traffic[0].alive) traffic[0] = {{900 + 1700 * std::cos(a), 420, 1700 * std::sin(a)}, a + PI / 2, true};
        if (traffic[1].alive) traffic[1] = {{-200 + std::fmod(time * 9, 2800.0), 4.2, 70}, 0, true};
        if (traffic[2].alive) {
            const double x = -4000 + std::fmod(time * 70, 7500.0);
            traffic[2] = {{x, std::max(4.2, (300 - x) * .0524), -55}, 0, true};
        }
        if (crashed) {
            crashTime += dt;
            if (crashTime > 5) {
                V3 to = site + V3(45 * std::cos(time * .25), 35, 45 * std::sin(time * .25)) - heli;
                const double d = glm::length(to);
                if (d > 1) heli += to / d * std::min(45 * dt, d);
            }
        }
        if (toLeave > 0 && (nextOut -= dt) <= 0) {
            nextOut = .25; --toLeave; ++out;
            if (walkers.size() < 80) walkers.push_back({door.x + Effects::rnd(-9, 9), 0, door.z + 3});
        }
        for (size_t i = 0; i < walkers.size(); ++i) {
            const V3 goal(door.x - 18 + 4.0 * (i % 10), 0, door.z + 45 + 2.5 * (i / 10));
            const V3 to = goal - V3(walkers[i].x, 0, walkers[i].z);
            if (const double d = glm::length(to); d > .5) walkers[i] += to / d * std::min(3.5 * dt, d);
            walkers[i].y = terrain.height(walkers[i].x, walkers[i].z);
        }
        for (auto& d : dummies) {
            d.vel.y -= G0 * dt;
            d.pos += d.vel * dt;
            const double floor = terrain.height(d.pos.x, d.pos.z) + .25;
            if (d.pos.y < floor) {
                d.pos.y = floor;
                d.vel = V3(d.vel.x * .9, std::abs(d.vel.y) * .2, d.vel.z * .9);
                d.spin *= .9;
            }
            const double r = glm::length(d.spin);
            if (r > .2) d.rot = glm::normalize(glm::angleAxis(r * dt, d.spin / r) * d.rot);
        }
    }
    static void hull(Pen& pen, V3 at, std::initializer_list<glm::dvec4> s, glm::vec3 c) { pen.hull(at, Q(1, 0, 0, 0), s, c); }
    int map = 0;
    void draw(Pen& pen) const {
        const glm::vec3 red(.8f, .1f, .08f), glass(.1f, .2f, .32f), dark(.08f), white(.92f);
        const Q q(1, 0, 0, 0); // rescue helicopter
        hull(pen, heli, {{3.6, -.2, .1, .1}, {3.0, -.1, .85, .7}, {1.6, 0, 1.15, 1.2}, {-1.2, 0, 1.1, 1.15}, {-2.6, .25, .6, .65}, {-7.4, .55, .16, .2}}, red);
        hull(pen, heli, {{3.66, -.05, .08, .08}, {3.05, .15, .8, .52}, {1.9, .4, 1.14, .62}, {1.4, .4, 1.16, .55}}, glass);
        hull(pen, heli, {{.9, 1.2, .3, .15}, {.3, 1.35, .75, .42}, {-1.6, 1.3, .6, .38}, {-2.4, .9, .2, .15}}, white);
        pen.rod(heli + V3(0, 1.6, 0), heli + V3(0, 2.2, 0), .14, dark);
        for (int i = 0; i < 4; ++i) {
            const Q r = glm::angleAxis(rotor + i * PI / 2, V3(0, 1, 0));
            pen.box(heli + V3(0, 2.2, 0) + r * V3(3.4, 0, 0), {3.3, .025, .17}, dark, r);
        }
        pen.box(heli + V3(-7.6, 1.2, 0), {.4, 1.0, .06}, red, glm::angleAxis(.3, V3(0, 0, 1)));
        pen.box(heli + V3(-6.4, .6, 0), {.35, .05, 1.1}, red);
        for (int i = 0; i < 4; ++i)
            pen.box(heli + V3(-7.45, .7, .28) + glm::angleAxis(rotor * 1.7 + i * PI / 2, V3(0, 0, 1)) * V3(.55, 0, 0), {.55, .07, .02}, dark,
                    glm::angleAxis(rotor * 1.7 + i * PI / 2, V3(0, 0, 1)));
        for (double z : {-1.25, 1.25}) {
            pen.rod(heli + V3(-2.2, -1.85, z), heli + V3(2.3, -1.85, z), .08, dark);
            pen.rod(heli + V3(2.3, -1.85, z), heli + V3(2.8, -1.55, z), .08, dark);
            for (double x : {-1.1, 1.2}) pen.rod(heli + V3(x, -1.85, z), heli + V3(x, -.9, z * .6), .07, dark);
        }
        for (double z : {-1.17, 1.17}) pen.box(heli + V3(-.2, .1, z), {.7, .14, .01}, white);
        for (size_t i = 0; i < walkers.size(); ++i) {
            const glm::vec3 shirt(.2f + .7f * (i % 3 == 0), .2f + .5f * (i % 3 == 1), .3f + .5f * (i % 3 == 2));
            pen.box(walkers[i] + V3(0, 1.15, 0), {.22, .4, .16}, shirt, q);
            pen.box(walkers[i] + V3(0, 1.72, 0), {.14, .15, .14}, {.8f, .6f, .45f}, q);
            pen.box(walkers[i] + V3(0, .38, 0), {.17, .38, .11}, dark, q);
        }
        const Q gable = glm::angleAxis(PI / 4, V3(1, 0, 0)); // village beside the airfield
        for (int i = 0; i < ((map == 2 || map == 5) ? 42 : 0); ++i) { // village only in the hills and forest
            const double x = -500 + (i % 14) * 48 + (i * 37 % 19), z = -210 - (i / 14) * 42 - (i * 53 % 17);
            const V3 at(x, terrain.height(x, z), z);
            pen.box(at + V3(0, 3, 0), {6, 3, 4}, i % 3 ? white : glm::vec3(.85f, .75f, .55f), q);
            pen.box(at + V3(0, 6, 0), {6.3, 2.8, 2.8}, {.55f, .14f, .09f}, gable);
            pen.box(at + V3(0, 1.2, 4.05), {.7, 1.2, .05}, dark, q);
            for (double wx : {-3.5, 3.5}) pen.box(at + V3(wx, 3.2, 4.05), {.9, .8, .05}, glass, q);
        }
        const V3 church(-90, terrain.height(-90, -350), -350);
        if (map == 2 || map == 5) {
            pen.box(church + V3(0, 14, 0), {4, 14, 4}, white, q);
            pen.box(church + V3(0, 29, 0), {3, 3, 3}, {.15f, .35f, .28f}, glm::angleAxis(PI / 4, V3(0, 0, 1)));
        }
        for (const auto& d : dummies) { // yellow crash test dummies
            const glm::vec3 y(.95f, .75f, .05f), black(.05f);
            auto part = [&](V3 p, V3 h, glm::vec3 c) { pen.box(d.pos + d.rot * p, h, c, d.rot); };
            part({0, 0, 0}, {.16, .36, .24}, y);
            part({0, .56, 0}, {.15, .17, .15}, y);
            part({.16, .58, 0}, {.01, .07, .07}, black);
            for (double z : {-1.0, 1.0}) {
                part({0, .05, z * .36}, {.08, .34, .08}, y);
                part({0, -.72, z * .13}, {.09, .38, .09}, y);
            }
        }
    }
};

inline void drawTruck(Pen& pen, V3 at, V3 facing, double time, int type = 0, double pitch = 0, double roll = 0, double bob = 0) {
    const V3 to = (facing - at) * V3(1, 0, 1);
    const Q q = glm::angleAxis(-std::atan2(to.z, to.x), V3(0, 1, 0));
    const V3 base = at + V3(0, terrain.height(at.x, at.z), 0);
    const Q body = q * glm::angleAxis(roll, V3(1, 0, 0)) * glm::angleAxis(pitch, V3(0, 0, 1)); // sprung body, planted wheels
    auto b = [&](V3 p, V3 h, glm::vec3 c) { pen.box(base + V3(0, bob, 0) + body * p, h, c, body); };
    const glm::vec3 lime = type == 1 ? glm::vec3(.9f, .1f, .05f) : type == 2 ? glm::vec3(.92f) : glm::vec3(.75f, .9f, .05f), red = type == 1 ? glm::vec3(.93f) : type == 2 ? glm::vec3(.05f, .12f, .4f) : glm::vec3(.8f, .07f, .03f), glass(.08f, .14f, .2f), white(.92f);
    b({-.8, 2.1, 0}, {4.2, 1.2, 1.55}, red);
    b({4.6, 2.0, 0}, {1.3, 1.3, 1.55}, red);
    b({5.3, 2.75, 0}, {.65, .55, 1.57}, glass);
    b({-.8, 2.1, 0}, {4.22, .18, 1.57}, lime);
    b({5.95, 1.0, 0}, {.25, .25, 1.6}, {.2f, .2f, .2f});
    b({1.5, 3.75, 0}, {2.6, .12, .12}, white); // boom and nozzle
    b({4.2, 3.75, 0}, {.3, .22, .22}, {.15f, .15f, .15f});
    for (double z : {-1.0, 1.0}) b({4.6, 3.45, z}, {.2, .12, .2}, int(time * 6 + z) % 2 ? glm::vec3(1, .1f, .1f) : glm::vec3(.1f, .3f, 1));
    for (double x : {-3.6, -1.6, 4.2})
        for (double z : {-1.6, 1.6}) {
            pen.cyl(base + q * V3(x, .85, z), .85, .3, {.04f, .04f, .04f}, q);
            pen.cyl(base + q * V3(x, .85, z), .4, .33, {.6f, .6f, .6f}, q);
        }
}

// Streets and moving cars for the city map.
inline void drawTraffic(Pen& pen, double time) {
    const glm::vec3 road(.13f, .13f, .14f), line(.85f, .75f, .2f), pavement(.45f);
    for (double side : {-1.0, 1.0})
        for (int row = 0; row < 4; ++row) {
            const double z = side * (235 + row * 190);
            for (double x = -1900; x < 3900; x += 100) {
                pen.quad({x, .05, z - 8}, {x + 100, .05, z - 8}, {x + 100, .05, z + 8}, {x, .05, z + 8}, pavement);
                pen.quad({x, .07, z - 6}, {x + 100, .07, z - 6}, {x + 100, .07, z + 6}, {x, .07, z + 6}, road);
                pen.quad({x + 10, .09, z - .15}, {x + 50, .09, z - .15}, {x + 50, .09, z + .15}, {x + 10, .09, z + .15}, line);
            }
            const glm::vec3 paint[] = {{.75f, .08f, .06f}, {.1f, .25f, .6f}, {.85f, .85f, .87f}, {.08f, .08f, .09f}, {.9f, .65f, .05f}};
            for (int i = 0; i < 16; ++i) {
                const int dir = i % 2 ? 1 : -1;
                const double x = -1900 + std::fmod(i * 367.0 + row * 91 + dir * time * (11 + i % 4 * 2) + 580000.0, 5800.0);
                const V3 at(x, .75, z + dir * 3);
                if (glm::distance(at, pen.eye) > 900) continue;
                const Q q = glm::angleAxis(dir > 0 ? 0.0 : PI, V3(0, 1, 0));
                const glm::vec3 c = paint[(i + row) % 5];
                pen.hull(at, q, {{2.3, -.1, .2, .1}, {2.15, 0, .85, .32}, {1.1, .08, .93, .4}, {-1.9, .1, .93, .42}, {-2.25, .05, .8, .35}, {-2.3, 0, .2, .1}}, c);
                pen.hull(at, q, {{1.05, .45, .8, .03}, {.35, .78, .75, .34}, {-1.1, .82, .75, .36}, {-1.85, .5, .78, .05}}, {.12f, .2f, .28f});
                pen.box(at + q * V3(-.4, 1.2, 0), {.72, .03, .7}, c, q);
                for (double wx : {-1.45, 1.45})
                    for (double wz : {-.88, .88}) {
                        pen.cyl(at + q * V3(wx, -.36, wz), .38, .14, {.04f, .04f, .04f}, q);
                        pen.cyl(at + q * V3(wx, -.36, wz), .2, .15, {.6f, .62f, .65f}, q);
                    }
                pen.box(at + q * V3(2.22, .02, 0), {.03, .08, .65}, {1, .95f, .7f}, q);
                pen.box(at + q * V3(-2.27, .05, 0), {.03, .08, .65}, {.9f, .05f, .03f}, q);
            }
        }
}

inline void drawAirport(Pen& pen) {
    const glm::vec3 concrete(.42f, .42f, .4f), asphalt(.14f, .14f, .15f), yellow(.95f, .75f, .05f), white(.85f);
    auto slab = [&](double x0, double z0, double x1, double z1, double y, glm::vec3 c) {
        pen.quad({x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}, c);
    };
    slab(440, 82, 1080, 156, .03, concrete); // apron
    slab(-400, -140, 2700, -100, .05, asphalt); // second runway
    for (double x = -360; x < 2660; x += 60) slab(x, -120.5, x + 30, -119.5, .08, white);
    for (double z : {-138.0, -102.0}) slab(-400, z - .5, 2700, z + .5, .08, white);
    for (double z = -135; z < -103; z += 5) { slab(-385, z, -355, z + 2.4, .09, white); slab(2655, z, 2685, z + 2.4, .09, white); }
    for (double x : {0.0, 900.0, 1800.0, 2600.0}) slab(x, -100, x + 18, -22, .05, asphalt); // crossovers
    for (double x = -200; x < 2600; x += 100) {
        slab(x, 60, x + 100, 80, .04, asphalt);
        slab(x, 69.8, x + 100, 70.2, .06, yellow);
    }
    for (double x : {0.0, 600.0, 1500.0, 2400.0}) slab(x, 22, x + 18, 60, .05, asphalt); // links
    for (int g = 0; g < 8; ++g) { // gates and jet bridges
        const double x = 500 + g * 70;
        slab(x - .25, 82, x + .25, 140, .06, yellow);
        pen.box({x - 9, 4.2, 146}, {1.4, 1.3, 9}, {.75f, .77f, .8f});
        for (double z = 139; z < 154; z += 2.5) pen.box({x - 7.55, 4.4, z}, {.06, .6, .8}, {.12f, .25f, .35f}); // bridge windows
        pen.box({x + 6, 9, 154}, {26, .4, 3}, white * .8f);                                                   // terminal roof edge
        pen.box({x, 5.2, 153.8}, {1.6, 1, .1}, {.95f, .75f, .05f});                                           // gate sign
        for (double a : {-16.0, 16.0}) pen.box({x + a, .4, 84}, {.25, .4, .25}, {1, .45f, .05f});              // cones
        pen.box({x - 9, 4.2, 136}, {2.2, 1.5, 1.6}, {.55f, .58f, .62f});
        for (double z : {138.0, 150.0}) pen.box({x - 9, 1.5, z}, {.3, 1.5, .3}, {.3f, .3f, .32f});
        pen.box({x, 3, 154}, {2, .8, .1}, {.05f, .2f, .6f});
        pen.box({x + 14, 1.2, 128}, {2.4, .9, 1.2}, yellow);          // baggage tug
        for (int c = 0; c < 3; ++c) pen.box({x + 19.0 + c * 3, 1.0, 128}, {1.2, .7, 1}, white * .7f);
        pen.box({x - 18, 1.7, 120}, {3.6, 1.3, 1.4}, white);           // fuel truck
        pen.cyl({x - 18, 2.9, 120}, 1.1, 2.6, white * .9f, glm::angleAxis(PI / 2, V3(0, 1, 0)));
        for (double a : {-20.5, -15.5}) pen.cyl({x + a - .0, .6, 120}, .6, 1.5, {.05f, .05f, .05f});
    }
    for (double x = -300; x <= 2700; x += 12) pen.box({x, .8, -190}, {.06, .8, .06}, white * .5f); // fence
    slab(-300, -190.1, 2700, -189.9, 1.4, white * .5f);
    pen.box({1120, 50, 140}, {9, 2.2, 9}, {.1f, .2f, .28f}); // tower cab
    pen.box({1120, 52.8, 140}, {10, .5, 10}, white * .7f);
    pen.rod({250, 0, -55}, {250, 8, -55}, .15, white);      // windsock
    pen.box({252, 7.8, -55}, {2, .5, .5}, {1, .45f, .05f});
}
}
