#pragma once
#include <cstdlib>
#include <vector>
#include "softbody_fracture.hpp"
#include "terrain.hpp"

namespace ac {
inline double charLevel = 0; // 0 clean, 1 burnt out
inline double windSpeed = 5, windDir = 0.8; // m/s and radians
enum class Kind { Glass, Metal, Fire, Smoke, Foam, Dust, Ember };
struct Particle { V3 pos, vel; double age, life, size; Kind kind; };

struct Effects {
    std::vector<Particle> list;
    V3 fireAt{0};
    double burning = 0, clock = 0, time = 0;
    int generation = 0; // bumps on reset
    bool boom = false;  // an explosion happened this step (for sound)
    double nextBlast = 0;
    void explode(V3 at, V3 carry, double power) { // power 0..1: fireball, shock ring, embers
        boom = true;
        for (int n = 0; n < int(25 + 110 * power); ++n)
            add(Kind::Fire, at + spray(2 + 6 * power), carry * .25 + spray(10 + 26 * power), rnd(.5, 1.4 + power), rnd(1.5, 3 + 5 * power));
        for (int n = 0; n < int(20 + 50 * power); ++n) {
            const double a = rnd(0, 6.283), v = rnd(18, 25 + 40 * power);
            add(Kind::Dust, at + V3(0, .8, 0), V3(std::cos(a) * v, rnd(0, 2), std::sin(a) * v), rnd(1, 2.5), rnd(1, 2.5));
        }
        for (int n = 0; n < int(30 + 90 * power); ++n)
            add(Kind::Ember, at + spray(3), carry * .3 + spray(20 + 25 * power), rnd(1.5, 4), rnd(.08, .22));
        for (int n = 0; n < int(8 + 20 * power); ++n)
            add(Kind::Smoke, at + spray(5), spray(9) + V3(0, 6, 0), rnd(4, 9), rnd(3, 4 + 4 * power));
    }
    std::vector<Impact> hits; // waiting for the mesh fracture

    static double rnd(double a, double b) { return a + (b - a) * (std::rand() / double(RAND_MAX)); }
    static V3 spray(double s) { return {rnd(-s, s), rnd(0, s), rnd(-s, s)}; }
    void add(Kind k, V3 p, V3 v, double life, double size) {
        if (list.size() < 2200) list.push_back({p, v, 0, life, size, k});
    }
    void clear() { list.clear(); burning = 0; hits.clear(); ++generation; }

    void update(double dt, Airframe& f) {
        for (const Impact& i : f.impacts) {
            const bool glass = i.segment == NOSE;
            for (int n = 0; n < (glass ? 90 : 25); ++n)
                add(glass ? Kind::Glass : Kind::Metal, i.pos + V3(0, 1, 0), i.vel * rnd(0.3, 0.9) + spray(14),
                    rnd(5, 12), glass ? rnd(0.08, 0.3) : rnd(0.2, 0.8));
            for (int n = 0; n < 12; ++n) add(Kind::Smoke, i.pos, spray(8), rnd(2, 4), rnd(1.5, 3)); // dust
            if (i.speed > 12 && burning <= 0) {
                burning = 20;
                fireAt = i.pos;
                explode(i.pos, i.vel, std::min(1.0, i.speed / 70.0)); // harder hit, bigger blast
                nextBlast = rnd(1.5, 5);
            }
        }
        hits.insert(hits.end(), f.impacts.begin(), f.impacts.end());
        f.impacts.clear();
        time += dt;
        if (burning > 0) {
            burning -= dt;
            if ((nextBlast -= dt) <= 0 && burning > 8) { // tanks and bottles cooking off
                nextBlast = rnd(3, 9);
                explode(fireAt + V3(rnd(-9, 9), 1, rnd(-9, 9)), V3(0), rnd(.1, .45));
            }
            if (rnd(0, 1) < dt * 25) add(Kind::Ember, fireAt + spray(5), V3(rnd(-2, 2), rnd(5, 11), rnd(-2, 2)), rnd(1, 3), rnd(.06, .16));
            if (glm::distance(fireAt, f.centroid()) > 6) // trail while sliding
                add(Kind::Fire, f.centroid() + spray(5), spray(4), rnd(.8, 2), rnd(3, 7));
            fireAt = glm::mix(fireAt, f.centroid() * V3(1, 0, 1), std::min(dt, 1.0));
            for (clock += dt; clock > 0.04; clock -= 0.04) {
                add(Kind::Fire, fireAt + spray(3), V3(0, rnd(3, 7), 0), rnd(0.5, 1.1), rnd(1, 2.5));
                add(Kind::Smoke, fireAt + spray(3) + V3(0, 3, 0), V3(rnd(1, 4), rnd(5, 9), 0), rnd(5, 8), rnd(2, 4));
            }
        }
        for (auto& p : list) {
            p.age += dt;
            const bool solid = p.kind == Kind::Glass || p.kind == Kind::Metal;
            if (p.kind == Kind::Ember) p.vel.y -= 2.5 * dt;
            if (solid) p.vel.y -= G0 * dt;
            p.vel *= 1.0 - dt * (solid ? 0.3 : 1.0);
            p.pos += p.vel * dt;
            if (p.pos.y > terrain.hills(p.pos.x, p.pos.z) + 1) continue; // well above ground: skip the costly crater lookup
            if (const double g = terrain.height(p.pos.x, p.pos.z) + .05; p.pos.y < g) { p.pos.y = g; p.vel = V3(p.vel.x * 0.6, -p.vel.y * 0.3, p.vel.z * 0.6); }
        }
        std::erase_if(list, [](const Particle& p) { return p.age > p.life; });
    }
};
}
