#pragma once
#include <algorithm>
#include <vector>
#include "effects.hpp"
#include "terrain.hpp"

namespace ac {
// Runtime Voronoi fracture: chunks are cut from the mesh around each impact point.
struct Chunk {
    V3 pos, vel, spin;
    Q rot{1, 0, 0, 0};
    std::vector<V3> local;
    std::vector<size_t> source; // triangle start index, for texture coordinates
    std::vector<V3> hull;       // a few extreme points for cheap ground contact
    double burn = 0;
};

struct Fracture {
    std::vector<Chunk> chunks;
    std::vector<char> gone; // triangles already broken off

    void reset(size_t triangles) { chunks.clear(); gone.assign(triangles, 0); }

    // p = current world position of every vertex (three per triangle)
    void hit(const Impact& h, const std::vector<V3>& p, double scale) {
        const double radius = std::clamp(h.speed * 0.6, 4.0, 14.0) * scale;
        std::vector<size_t> near;
        std::vector<V3> centre;
        for (size_t i = 0; i + 2 < p.size(); i += 3) {
            const V3 c = (p[i] + p[i + 1] + p[i + 2]) / 3.0;
            if (!gone[i / 3] && glm::distance(c, h.pos) < radius) { near.push_back(i); centre.push_back(c); }
        }
        if (near.empty() || chunks.size() > 160) return;
        std::vector<V3> seeds; // random every time, packed more tightly near the hit
        const int count = std::clamp(int(h.speed), 8, 24);
        for (int s = 0; s < count; ++s) {
            V3 a = centre[std::rand() % centre.size()];
            const V3 b = centre[std::rand() % centre.size()];
            seeds.push_back(glm::distance(a, h.pos) < glm::distance(b, h.pos) ? a : b);
        }
        std::vector<Chunk> cells(seeds.size());
        for (size_t t = 0; t < near.size(); ++t) {
            size_t best = 0;
            for (size_t s = 1; s < seeds.size(); ++s)
                { const V3 a = centre[t] - seeds[s], b = centre[t] - seeds[best]; if (glm::dot(a, a) < glm::dot(b, b)) best = s; }
            cells[best].source.push_back(near[t]);
            gone[near[t] / 3] = 1;
        }
        for (auto& c : cells) {
            if (c.source.empty()) continue;
            c.pos = V3(0);
            for (size_t i : c.source) c.pos += (p[i] + p[i + 1] + p[i + 2]) / (3.0 * c.source.size());
            for (size_t i : c.source)
                for (int a = 0; a < 3; ++a) c.local.push_back(p[i + a] - c.pos);
            c.vel = h.vel * Effects::rnd(0.4, 0.9) + Effects::spray(10);
            c.spin = V3(Effects::rnd(-4, 4), Effects::rnd(-4, 4), Effects::rnd(-4, 4));
            for (int axis = 0; axis < 6; ++axis) {
                V3 best(0);
                double far = -1e9;
                for (const V3& v : c.local) {
                    const double d = v[axis / 2] * (axis % 2 ? 1 : -1);
                    if (d > far) { far = d; best = v; }
                }
                c.hull.push_back(best);
            }
            chunks.push_back(std::move(c));
        }
    }

    void step(double dt, Effects& fx) {
        for (auto& c : chunks) {
            c.vel.y -= G0 * dt;
            c.pos += c.vel * dt;
            const double rate = glm::length(c.spin);
            if (rate > 1e-3) c.rot = glm::normalize(glm::angleAxis(rate * dt, c.spin / rate) * c.rot);
            double sink = 0;
            for (const V3& v : c.hull) {
                const V3 w = c.pos + c.rot * v;
                sink = std::max(sink, terrain.height(w.x, w.z) - w.y);
            }
            if (sink > 0) { // bounce and skid on the real terrain surface
                c.pos.y += sink;
                c.vel = V3(c.vel.x, std::abs(c.vel.y) * 0.25, c.vel.z) * std::max(0.0, 1.0 - 2.0 * dt);
                c.spin *= std::max(0.0, 1.0 - 5.0 * dt);
            }
            // fire: caught from the main blaze or from a touching piece, then burns out
            if (c.burn == 0 && fx.burning > 0 && glm::distance(c.pos, fx.fireAt) < 9) c.burn = 14;
            if (c.burn > 0) {
                c.burn = std::max(-1.0, c.burn - dt);
                if (c.burn <= 0) c.burn = -1;
                if (Effects::rnd(0, 1) < dt * 4) {
                    fx.add(Kind::Fire, c.pos, V3(0, 3, 0) + Effects::spray(1), .7, 1.1);
                    if (Effects::rnd(0, 1) < .4) fx.add(Kind::Smoke, c.pos + V3(0, 1, 0), V3(1, 5, 0), 4, 1.5);
                }
                if (c.burn > 0 && c.burn < 12 && Effects::rnd(0, 1) < dt)
                    for (auto& o : chunks)
                        if (o.burn == 0 && glm::distance(o.pos, c.pos) < 6) { o.burn = 14; break; }
            }
        }
    }
};
}
