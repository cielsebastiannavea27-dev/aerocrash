#pragma once
#include <random>
#include "city.hpp"
#include "renderer_vertex.hpp"

namespace ac {
inline const char* MAPS[] = {"City airport", "Island", "Mountain valley", "Desert dusk",
    "Arctic snowfield", "Autumn forest", "Metropolis", "Red canyon"};


struct World {
    int map = 0;
    City city;
    std::vector<V3> trees, trucks;
    struct Fall { double angle = 0, spin = 0, x = 1, z = 0; bool broken = false; };
    std::vector<Fall> falls; // one per tree
    bool treeSnapped = false;
    struct Car { double heading = 3.14159, speed = 0, pitch = 0, pv = 0, roll = 0, rv = 0, bob = 0, bv = 0, ground = 0; };
    std::vector<Car> cars;
    double response = 0;
    std::vector<V3> wood, woodN; // tree triangles, built once per map
    std::vector<glm::vec2> woodUV;

    void build(int m) {
        map = m; response = 0;  falls.clear(); trees.clear(); wood.clear(); woodN.clear(); woodUV.clear(); trucks.clear();
        std::mt19937 rng(m + 3);
        auto r = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); };
        city.build(m);
        for (int g = 0; g < (m == 3 || m == 7 ? 12 : m == 6 ? 40 : m == 5 ? 260 : m == 4 ? 60 : 150); ++g) { // groves
            const V3 centre(r(-2200, 4800), 0, (g % 2 ? 1 : -1) * r(95, 620));
            for (int i = 0; i < 9; ++i) {
                const V3 t = centre + V3(r(-32, 32), 0, r(-32, 32));
                const bool lake = m == 5 && t.x > 500 && t.x < 1900 && t.z > 240 && t.z < 640;
                if (!lake && std::abs(t.z) > 70 && !(t.z < -90 && t.z > -150)) {  trees.push_back(t); falls.push_back({}); grow(t, rng); }
            }
        }
        for (int i = 0; i < 5; ++i) trucks.push_back({370.0 + i * 16, 0, 100}); // 3 fire, ambulance, police
        cars.assign(trucks.size(), Car{});
    }
    void grow(V3 at, std::mt19937& rng) {
        auto r = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); };
        auto tri = [&](V3 p, glm::vec2 uv, V3 n) { wood.push_back(p); woodUV.push_back(uv); woodN.push_back(n); };
        auto card = [&](V3 c, V3 u, V3 v, float u0, float u1, V3 na, V3 nb) {
            const V3 p[4]{c - u - v, c + u - v, c + u + v, c - u + v};
            const glm::vec2 t[4]{{u0, 0}, {u1, 0}, {u1, 1}, {u0, 1}};
            const V3 n[4]{na, nb, nb, na};
            for (int i : {0, 1, 2, 0, 2, 3}) tri(p[i], t[i], n[i]);
        };
        const double h = r(8, 16), wide = h * r(.24, .36);
        for (int i = 0; i < 5; ++i) { // trunk
            const double a = i * 1.2566, b = a + 1.2566;
            const V3 na(std::cos(a), 0, std::sin(a)), nb(std::cos(b), 0, std::sin(b));
            card(at + (na + nb) * .13 + V3(0, h * .26, 0), (nb - na) * .13, V3(0, h * .26, 0), .55f, .95f, na, nb);
        }
        const V3 crown = at + V3(0, h * .65, 0);
        for (int i = 0; i < 16; ++i) { // leaf clumps fill an ellipsoid
            const V3 d = glm::normalize(V3(r(-1, 1), r(-.8, 1), r(-1, 1)));
            const V3 c = crown + d * V3(wide, h * .28, wide) * r(.35, .9);
            const V3 u = glm::normalize(glm::cross(d, V3(r(-1, 1), r(-1, 1), r(-1, 1)))), v = glm::cross(d, u);
            const V3 n = glm::normalize(d + V3(0, .4, 0));
            card(c, u * wide * .65, v * wide * .65, 0.f, .5f, n, n);
        }
    }
    int collide(Airframe& f, Effects& fx) {
        const V3 mid = f.centroid();
        for (size_t i = 0; i < trees.size(); ++i) {
            if (falls[i].broken || glm::distance(trees[i] * V3(1, 0, 1), mid * V3(1, 0, 1)) > 60) continue;
            for (auto& n : f.nodes) {
                if (std::hypot(n.pos.x - trees[i].x, n.pos.z - trees[i].z) > 2.5 || n.pos.y > 13) continue;
                const V3 v = (n.pos - n.prev) * V3(1, 0, 1);
                const double len = glm::length(v);
                falls[i].broken = treeSnapped = true;
                if (len > 1e-6) { falls[i].x = v.x / len; falls[i].z = v.z / len; }
                n.prev = glm::mix(n.prev, n.pos, .35); // the trunk takes some speed
                for (int k = 0; k < 24; ++k)
                    fx.add(Kind::Metal, trees[i] + V3(0, 2, 0) + Effects::spray(1.5), Effects::spray(8) + V3(0, 4, 0), 2.5, .25);
                break;
            }
        }
        return city.collide(f, fx);
    }

    void update(double dt, V3 crash, Effects& fx) {
        city.update(dt, fx);
        for (Fall& t : falls)
            if (t.broken && t.angle < 1.45) { t.spin += (.3 + 2.6 * std::sin(t.angle)) * dt; t.angle = std::min(1.45, t.angle + t.spin * dt); }
        if (fx.burning > 0) response += dt;
        for (size_t i = 0; i < trucks.size(); ++i) {
            Car& c = cars[i];
            V3& at = trucks[i];
            double want = 0, goalHeading = c.heading;
            const V3 site = crash * V3(1, 0, 1);
            if (response > 4 + i * 1.2) {
                // stay on the service road (z = 100) until level with the wreck, then turn off to it
                const bool onRoad = std::abs(site.x - at.x) > 45 && std::abs(at.z - 100) < 25;
                const V3 park = site + V3((double(i) - 2) * 13, 0, i < 3 ? 32 : 46);
                const V3 goal = onRoad ? V3(at.x + (site.x > at.x ? 30 : -30), 0, 100 + (i % 2 ? 3 : -3)) : park;
                const V3 to = goal - at * V3(1, 0, 1);
                const double d = glm::length(to), left = glm::distance(park, at * V3(1, 0, 1));
                if (left > 2.5) {
                    goalHeading = std::atan2(to.z, to.x);
                    want = std::min(28.0, 3 + left * .5);
                    if (glm::distance(site, at) < 27) want = 0; // never drive into the wreck
                }
                for (size_t j = 0; j < i; ++j) { // give way to the vehicle ahead
                    const V3 gap = (trucks[j] - at) * V3(1, 0, 1);
                    if (glm::length(gap) < 13 && glm::dot(gap, V3(std::cos(c.heading), 0, std::sin(c.heading))) > 0) want = std::min(want, 2.0);
                }
            }
            const double turn = std::remainder(goalHeading - c.heading, 6.283185307);
            c.heading += std::clamp(turn, -1.1 * dt, 1.1 * dt);
            want *= std::max(.3, 1 - std::abs(turn) * .5); // brake for corners
            const double accel = std::clamp(want - c.speed, -11.0 * dt, 5.0 * dt);
            c.speed += accel;
            const V3 ahead(std::cos(c.heading), 0, std::sin(c.heading)), side(-ahead.z, 0, ahead.x);
            at += ahead * (c.speed * dt);
            // suspension: damped springs pushed by the ground, braking and cornering
            auto h = [&](V3 p) { return terrain.height(p.x, p.z); };
            const double step = std::min(dt, .02), ground = h(at);
            const double pitchTo = std::atan2(h(at + ahead * 3.5) - h(at - ahead * 3.5), 7.0) + accel / std::max(dt, 1e-4) * .006;
            const double rollTo = std::atan2(h(at - side * 1.6) - h(at + side * 1.6), 3.2) + std::clamp(turn, -1.0, 1.0) * c.speed * .004;
            c.bv += std::clamp(c.ground - ground, -.4, .4) * 9;
            c.ground = ground;
            c.pv += ((pitchTo - c.pitch) * 60 - c.pv * 7) * step; c.pitch += c.pv * step;
            c.rv += ((rollTo - c.roll) * 55 - c.rv * 6) * step; c.roll += c.rv * step;
            c.bv += (-c.bob * 90 - c.bv * 8) * step; c.bob = std::clamp(c.bob + c.bv * step, -.35, .35);
            if (i < 3 && response > 4 && glm::distance(site, at) < 34 && fx.burning > 0 && Effects::rnd(0, 1) < dt * 30) {
                const V3 to = glm::normalize(site - at * V3(1, 0, 1) + V3(.01, 0, 0));
                fx.add(Kind::Foam, at + V3(0, 4, 0), to * 22.0 + V3(0, 8, 0) + Effects::spray(3), 1.6, 1.2);
                fx.burning -= dt * 2;
            }
        }
    }
    bool sirens() const { for (const Car& c : cars) if (c.speed > 1) return true; return false; }

    // facade = window-textured surfaces; flat = plain colour (stored in the normal).
    void draw(std::vector<Vertex>& facade, std::vector<Vertex>& flat, V3 eye) const {
        auto quad = [&](std::vector<Vertex>& out, V3 a, V3 b, V3 c, V3 d, glm::vec3 n, float u, float v) {
            const V3 p[4]{a, b, c, d};
            const glm::vec2 t[4]{{0, 0}, {u, 0}, {u, v}, {0, v}};
            for (int i : {0, 1, 2, 0, 2, 3}) out.push_back({glm::vec3(p[i] - eye), n, t[i]});
        };
        auto box = [&](V3 c, double hx, double hz, double h, glm::vec3 col, bool windows) {
            const V3 p[4]{c + V3(-hx, 0, -hz), c + V3(hx, 0, -hz), c + V3(hx, 0, hz), c + V3(-hx, 0, hz)};
            const V3 up(0, h, 0);
            for (int i = 0; i < 4; ++i) {
                const V3 a = p[i], b = p[(i + 1) % 4], side = b - a;
                const glm::vec3 n = glm::normalize(glm::vec3(side.z, 0, -side.x));
                if (windows) quad(facade, a, b, b + up, a + up, n, float(glm::length(side) / 16), float(h / 16));
                else quad(flat, a, b, b + up, a + up, col * (i % 2 ? .75f : 1.f), 1, 0);
            }
            quad(flat, p[0] + up, p[1] + up, p[2] + up, p[3] + up, col * .6f, 1, 0);
        };
        const glm::vec3 ground = map == 3 ? glm::vec3(.62f, .48f, .3f) : glm::vec3(.08f, .3f, .46f);
        if (map == 1 || map == 3)
            for (double s : {-1.0, 1.0})
                quad(flat, {-6000, -.2, s * 270}, {8000, -.2, s * 270}, {8000, -.2, s * 6000}, {-6000, -.2, s * 6000}, ground, 1, 0);
        city.draw(facade, flat, eye);
        auto slab = [&](double x0, double z0, double x1, double z1, double y, glm::vec3 c) {
            quad(flat, {x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}, c, 1, 0);
        };
        if (map == 4) { // polar station: ice domes, a radar mast and jagged snow peaks
            for (int i = 0; i < 6; ++i)
                for (int ring = 0; ring < 5; ++ring) {
                    const double x = 200 + i * 75.0, rad = 22 * std::cos(ring * .3);
                    box({x, ring * 5.0, -330}, rad, rad, 5, ring % 2 ? glm::vec3(.9f, .35f, .1f) : glm::vec3(.85f, .88f, .93f), false);
                }
            box({760, 0, -330}, 2, 2, 60, {.3f, .3f, .34f}, false);
            box({760, 60, -330}, 16, 3, 3, {.9f, .2f, .15f}, false);
            for (int i = 0; i < 36; ++i) {
                const V3 c(-3200 + (i / 2) * 470.0, 0, (i % 2 ? 1 : -1) * (1100 + (i * 211) % 600));
                const double h = 220 + (i * 131) % 380, r = h * .8;
                const V3 b[4]{c + V3(-r, 0, -r), c + V3(r, 0, -r), c + V3(r, 0, r), c + V3(-r, 0, r)}, top = c + V3((i % 3 - 1) * 60.0, h, 0);
                for (int k = 0; k < 4; ++k) quad(flat, b[k], b[(k + 1) % 4], top, top, glm::vec3(.62f, .7f, .82f) * (.8f + .1f * k), 1, 0);
            }
        }
        if (map == 5) { // forest lake with log cabins and fire lookout towers
            slab(500, 240, 1900, 640, .15, {.07f, .2f, .3f});
            for (int i = 0; i < 14; ++i) box({540 + i * 100.0, 0, 215}, 16, 12, 7, i % 2 ? glm::vec3(.3f, .16f, .08f) : glm::vec3(.45f, .25f, .12f), false);
            for (double x : {100.0, 2300.0}) {
                for (double dx : {-5.0, 5.0})
                    for (double dz : {-5.0, 5.0}) box({x + dx, 0, 420 + dz}, 1, 1, 32, {.25f, .15f, .09f}, false);
                box({x, 32, 420}, 12, 12, 7, {.6f, .12f, .08f}, false);
            }
        }
        if (map == 6) { // a river through the city, crossed by suspension bridges
            slab(-3000, -212, 4800, -172, .12, {.05f, .14f, .22f});
            for (double x = -1500; x <= 3300; x += 800) {
                box({x, 1, -192}, 16, 46, 1.5, {.2f, .21f, .24f}, false);
                for (double z : {-214.0, -170.0}) box({x, 0, z}, 3, 3, 38, {.8f, .14f, .1f}, false);
                box({x, 36, -192}, 2, 44, 2, {.8f, .14f, .1f}, false);
            }
        }
        if (map == 7) // desert outpost: natural rock arches and water towers
            for (int i = 0; i < 5; ++i) {
                const double x = -400 + i * 620.0, z = i % 2 ? 330.0 : -330.0;
                for (double dx : {-38.0, 38.0}) box({x + dx, 0, z}, 20, 24, 70, {.6f, .28f, .14f}, false);
                box({x, 66, z}, 96, 24, 20, {.68f, .36f, .18f}, false);
                for (double dx : {-6.0, 6.0}) box({x + 180 + dx, 0, z * .7}, 1.4, 1.4, 22, {.3f, .3f, .32f}, false);
                box({x + 180, 22, z * .7}, 16, 16, 11, {.75f, .76f, .8f}, false);
            }
        if (map == 7)
            for (int i = 0; i < 46; ++i) { // flat-topped mesas in rock bands
                const V3 m(-3400 + (i / 2) * 390.0, 0, (i % 2 ? 1 : -1) * (620 + (i * 193) % 900));
                const double h = 90 + (i * 97) % 260, w = 90 + (i * 61) % 150;
                const int bands = 5;
                for (int b = 0; b < bands; ++b) {
                    const double y0 = h * b / bands, y1 = h * (b + 1) / bands, r0 = w * (1.35 - .09 * b), r1 = w * (1.3 - .09 * b);
                    const V3 lo[4]{m + V3(-r0, y0, -r0), m + V3(r0, y0, -r0), m + V3(r0, y0, r0), m + V3(-r0, y0, r0)};
                    const V3 hi[4]{m + V3(-r1, y1, -r1), m + V3(r1, y1, -r1), m + V3(r1, y1, r1), m + V3(-r1, y1, r1)};
                    const glm::vec3 rock = (b % 2 ? glm::vec3(.56f, .22f, .1f) : glm::vec3(.68f, .38f, .2f));
                    for (int k = 0; k < 4; ++k) quad(flat, lo[k], lo[(k + 1) % 4], hi[(k + 1) % 4], hi[k], rock * (.7f + .1f * k), 1, 0);
                    quad(flat, hi[0], hi[1], hi[2], hi[3], rock * 1.05f, 1, 0);
                }
            }
        if (map == 2)
            for (int i = 0; i < 40; ++i) { // mountain ring
                const V3 m(-3000 + (i / 2) * 450.0, 0, (i % 2 ? 1 : -1) * (1300 + (i * 137) % 500));
                const double h = 350 + (i * 211) % 450, w = h * 1.4;
                const V3 p[4]{m + V3(-w, 0, -w), m + V3(w, 0, -w), m + V3(w, 0, w), m + V3(-w, 0, w)}, peak = m + V3(0, h, 0);
                for (int k = 0; k < 4; ++k)
                    quad(flat, p[k], p[(k + 1) % 4], peak, peak, glm::vec3(.28f, .3f, .27f) * (.75f + .12f * k), 1, 0);
            }
        for (double x = -300; x <= 2700; x += 60) // runway and approach lights
            for (double z : {-25.0, 25.0})
                box({x, 0, z}, .5, .5, .9, x < -200 ? glm::vec3(.2f, 1, .3f) : (x > 2600 ? glm::vec3(1, .15f, .1f) : glm::vec3(1, .95f, .7f)), false);
        for (double x = -900; x < -320; x += 40) box({x, 0, 0}, .6, 4, .8, {1, 1, .9f}, false);
    }
};
}
