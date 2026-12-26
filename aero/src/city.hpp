#pragma once
#include <random>
#include "effects.hpp"
#include "renderer_vertex.hpp"
#include "terrain.hpp"

namespace ac {
// Buildings and houses are stacks of structural cells that break off and lose support.
struct Block {
    V3 origin, cell;
    int nx, ny, nz;
    bool house, damaged = false;
    glm::vec3 wall, roof;
    std::vector<char> alive;
    int id(int x, int y, int z) const { return (y * nz + z) * nx + x; }
    bool has(int x, int y, int z) const { return x >= 0 && y >= 0 && z >= 0 && x < nx && y < ny && z < nz && alive[id(x, y, z)]; }
    double top() const { return ny * cell.y; }
    V3 centre(int x, int y, int z) const { return origin + V3((x + .5) * cell.x, (y + .5) * cell.y, (z + .5) * cell.z); }
};
struct Debris { V3 pos, vel, spin, half; Q rot{1, 0, 0, 0}; glm::vec3 col; };

// The part of a tower above the impact: it leans, sinks into the floors below, then shatters.
struct Topple {
    size_t block; int level; V3 dir, hit; Block top; double wait = 1.6, angle = 0, spin = .03, crush = 0, fire = 0; bool falling = false, done = false;
    V3 pivot() const {
        const V3 half(top.nx * top.cell.x * .5, 0, top.nz * top.cell.z * .5);
        return top.origin + half + V3(dir.x * half.x, level * top.cell.y, dir.z * half.z);
    }
    Q turn() const { return glm::angleAxis(angle, glm::cross(V3(0, 1, 0), dir)); }
};

struct City {
    std::vector<Topple> topples;
    std::vector<char> doomed;
    std::vector<Block> blocks;
    std::vector<Debris> debris;
    double timer = 0;
    void clear() { blocks.clear(); debris.clear(); topples.clear(); doomed.clear(); }
    void add(double x, double z, double w, double d, double h, bool house, glm::vec3 wall, glm::vec3 roof = glm::vec3(.3f)) {
        const int nx = house ? 2 : std::max(2, int(w / 8)), nz = house ? 2 : std::max(2, int(d / 8)), ny = house ? 2 : std::max(2, int(h / 7));
        blocks.push_back({V3(x - w / 2, 0, z - d / 2), V3(w / nx, h / ny, d / nz), nx, ny, nz, house, false, wall, roof,
                          std::vector<char>(size_t(nx) * ny * nz, 1)});
    }
    void release(Block& b, int x, int y, int z, V3 push, Effects& fx) {
        if (!b.has(x, y, z)) return;
        b.alive[b.id(x, y, z)] = 0;
        b.damaged = true;
        const V3 c = b.centre(x, y, z);
        if (debris.size() < 260)
            debris.push_back({c, push * Effects::rnd(.1, .4) + Effects::spray(3), Effects::spray(2), b.cell * .46, Q(1, 0, 0, 0), b.wall});
        for (int i = 0; i < 7; ++i) // window glass bursts outward
            fx.add(Kind::Glass, c + V3(Effects::rnd(-.5, .5) * b.cell.x, Effects::rnd(-.5, .5) * b.cell.y, Effects::rnd(-.5, .5) * b.cell.z),
                   push * .2 + Effects::spray(12), Effects::rnd(2, 6), Effects::rnd(.12, .4));
        if (Effects::rnd(0, 1) < .5) fx.add(Kind::Smoke, c, Effects::spray(5), Effects::rnd(3, 6), Effects::rnd(2, 5));
    }
    // Returns -1 none, 0 fuselage strike, 1 left wing, 2 right wing.
    int collide(Airframe& f, Effects& fx) {
        int result = -1;
        for (auto& b : blocks)
            for (auto& n : f.nodes) {
                const V3 q = n.pos - b.origin;
                if (q.x < 0 || q.z < 0 || q.y < 0 || q.y >= b.top() || q.x >= b.nx * b.cell.x || q.z >= b.nz * b.cell.z) continue;
                const int x = int(q.x / b.cell.x), y = int(q.y / b.cell.y), z = int(q.z / b.cell.z);
                if (!b.has(x, y, z)) continue;
                const V3 vel = (n.pos - n.prev) * 240.0;
                const double speed = glm::length(vel);
                const size_t index = size_t(&b - blocks.data());
                doomed.resize(blocks.size(), 0);
                if (speed > 28 && !b.house && b.ny >= 5 && y >= 1 && y < b.ny - 1 && !doomed[index]) { // a tower takes a mortal hit
                    doomed[index] = 1;
                    const V3 dir = std::abs(vel.x) > std::abs(vel.z) ? V3(vel.x > 0 ? 1 : -1, 0, 0) : V3(0, 0, vel.z > 0 ? 1 : -1);
                    topples.push_back({index, y + 1, dir, n.pos, b});
                    fx.explode(n.pos, vel * .15, 1.0);
                }
                if (!f.wrecked || speed > 12) {
                    const int reach = f.wrecked && speed < 40 ? 0 : 1;
                    for (int dx = -reach; dx <= reach; ++dx)
                        for (int dz = -reach; dz <= reach; ++dz) release(b, x + dx, y, z + dz, vel, fx);
                    n.prev = glm::mix(n.prev, n.pos, 0.25); // the wall absorbs momentum
                } else {
                    n.pos = n.prev;
                }
                if (!f.wrecked) {
                    const double wing = n.rest.z / f.scale;
                    result = std::abs(wing) < 8 || result == 0 ? 0 : (wing < 0 ? 1 : 2);
                }
            }
        return result;
    }
    void update(double dt, Effects& fx) {
        if ((timer += dt) > 0.12) { // progressive collapse of unsupported cells
            timer = 0;
            for (auto& b : blocks) {
                if (!b.damaged) continue;
                std::vector<char> held(b.alive.size(), 0);
                for (int y = 0; y < b.ny; ++y) {
                    for (int z = 0; z < b.nz; ++z)
                        for (int x = 0; x < b.nx; ++x)
                            held[b.id(x, y, z)] = b.has(x, y, z) && (y == 0 || held[b.id(x, y - 1, z)]);
                    const auto below = held;
                    for (int z = 0; z < b.nz; ++z)
                        for (int x = 0; x < b.nx; ++x)
                            if (b.has(x, y, z) && ((x > 0 && below[b.id(x - 1, y, z)]) || (x + 1 < b.nx && below[b.id(x + 1, y, z)]) ||
                                                   (z > 0 && below[b.id(x, y, z - 1)]) || (z + 1 < b.nz && below[b.id(x, y, z + 1)])))
                                held[b.id(x, y, z)] = 1;
                }
                int budget = 5;
                for (int y = 0; y < b.ny && budget > 0; ++y) {
                    int left = 0;
                    for (int z = 0; z < b.nz; ++z)
                        for (int x = 0; x < b.nx; ++x) left += b.has(x, y, z);
                    const bool crushed = y > 0 && left * 2 < b.nx * b.nz; // floor too weak
                    for (int z = 0; z < b.nz && budget > 0; ++z)
                        for (int x = 0; x < b.nx && budget > 0; ++x)
                            if (b.has(x, y, z) && (crushed || !held[b.id(x, y, z)])) { release(b, x, y, z, V3(0, -6, 0), fx); --budget; }
                }
            }
        }
        for (auto& t : topples) {
            if (t.done) continue;
            Block& base = blocks[t.block];
            if ((t.fire -= dt) <= 0) { // burning floor and billowing smoke
                t.fire = .07;
                const V3 at = t.hit + V3(Effects::rnd(-.5, .5) * base.nx * base.cell.x * .6, Effects::rnd(-3, 3), Effects::rnd(-.5, .5) * base.nz * base.cell.z * .6);
                fx.add(Kind::Fire, at, V3(0, 6, 0), 1.1, Effects::rnd(2.5, 5.5));
                fx.add(Kind::Smoke, at + V3(0, 4, 0), V3(1.5, 8, .5) + Effects::spray(2), 8, Effects::rnd(4, 7));
            }
            if (!t.falling) {
                if ((t.wait -= dt) > 0) continue;
                t.falling = true; // detach everything above the impact
                t.top = base;
                for (int y = 0; y < base.ny; ++y)
                    for (int z = 0; z < base.nz; ++z)
                        for (int x = 0; x < base.nx; ++x) (y < t.level ? t.top.alive : base.alive)[base.id(x, y, z)] = 0;
                base.damaged = true;
                continue;
            }
            t.spin += (.05 + .55 * std::sin(t.angle)) * dt;
            t.angle += t.spin * dt;
            if ((t.crush += dt) > .55 && t.level > 1) { // the weight pancakes the floor underneath
                t.crush = 0;
                --t.level;
                t.top.origin.y -= t.top.cell.y;
                for (int z = 0; z < base.nz; ++z)
                    for (int x = 0; x < base.nx; ++x) release(base, x, t.level, z, t.dir * 14.0, fx);
                for (int i = 0; i < 10; ++i)
                    fx.add(Kind::Dust, t.pivot() + Effects::spray(8), Effects::spray(14), Effects::rnd(2.5, 4.5), Effects::rnd(3, 6));
            }
            const double height = (t.top.ny - t.level) * t.top.cell.y;
            if (t.angle > 1.15 || t.pivot().y + height * std::cos(t.angle) < height * .45) { // it breaks up
                t.done = true;
                const Q q = t.turn();
                for (int y = t.level; y < t.top.ny; ++y)
                    for (int z = 0; z < t.top.nz; ++z)
                        for (int x = 0; x < t.top.nx; ++x) {
                            if (!t.top.alive[t.top.id(x, y, z)]) continue;
                            V3 p = t.pivot() + q * (t.top.centre(x, y, z) - t.pivot());
                            p.y = std::max(p.y, 2.0);
                            if (debris.size() < 520)
                                debris.push_back({p, t.dir * Effects::rnd(3, 14) + Effects::spray(6), Effects::spray(2.5), t.top.cell * .42, q, t.top.wall * float(Effects::rnd(.6, 1.0))});
                            fx.add(Kind::Dust, p, Effects::spray(12) + V3(0, 3, 0), Effects::rnd(4, 8), Effects::rnd(4, 9));
                        }
                fx.boom = true;
            }
        }
        const size_t count = debris.size();
        for (size_t i = 0; i < count; ++i) {
            Debris d = debris[i];
            d.vel.y -= G0 * dt;
            d.pos += d.vel * dt;
            const double r = glm::length(d.spin);
            if (r > .05) d.rot = glm::normalize(glm::angleAxis(r * dt, d.spin / r) * d.rot);
            const double floor = terrain.height(d.pos.x, d.pos.z) + std::min({d.half.x, d.half.y, d.half.z});
            if (d.pos.y < floor) {
                d.pos.y = floor;
                if (d.vel.y < -14 && d.half.x > 1.2 && debris.size() < 400) { // large pieces split on landing
                    d.half *= V3(.5, .7, .6);
                    debris.push_back({d.pos + Effects::spray(2), d.vel * V3(.4, -.2, .4) + Effects::spray(5), Effects::spray(3), d.half, d.rot, d.col});
                    fx.add(Kind::Smoke, d.pos, Effects::spray(6), 4, 4);
                }
                d.vel = V3(d.vel.x * .6, std::abs(d.vel.y) * .15, d.vel.z * .6);
                d.spin *= .5;
                d.rot = glm::normalize(glm::slerp(d.rot, Q(1, 0, 0, 0), std::min(dt * 2, 1.0)));
            }
            debris[i] = d;
        }
    }
    void draw(std::vector<Vertex>& facade, std::vector<Vertex>& flat, V3 eye) const {
        auto quad = [&](std::vector<Vertex>& out, V3 a, V3 b, V3 c, V3 d, glm::vec3 n, float u = 1, float v = 0) {
            const V3 p[4]{a, b, c, d};
            const glm::vec2 t[4]{{0, 0}, {u, 0}, {u, v}, {0, v}};
            for (int i : {0, 1, 2, 0, 2, 3}) out.push_back({glm::vec3(p[i] - eye), n, t[i]});
        };
        const int dirs[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
        std::vector<std::pair<const Block*, const Topple*>> shown;
        for (const auto& b : blocks) shown.push_back({&b, nullptr});
        for (const auto& t : topples)
            if (t.falling && !t.done) shown.push_back({&t.top, &t});
        for (const auto& [block, lean] : shown) {
            const Block& b = *block;
            if (glm::distance(b.origin, eye) > 3200) continue;
            const size_t from[2]{facade.size(), flat.size()};
            for (int y = 0; y < b.ny; ++y)
                for (int z = 0; z < b.nz; ++z)
                    for (int x = 0; x < b.nx; ++x) {
                        if (!b.has(x, y, z)) continue;
                        const V3 o = b.origin + V3(x * b.cell.x, y * b.cell.y, z * b.cell.z), X(b.cell.x, 0, 0), Y(0, b.cell.y, 0), Z(0, 0, b.cell.z);
                        const V3 c[4]{o, o + X, o + X + Z, o + Z};
                        for (int f = 0; f < 4; ++f) {
                            if (b.has(x + dirs[f][0], y, z + dirs[f][1])) continue;
                            const V3 p = c[f], q = c[(f + 1) % 4], out(dirs[f][0], 0, dirs[f][1]), side = q - p;
                            if (!b.house) {
                                quad(facade, p, q, q + Y, p + Y, glm::vec3(out), float(glm::length(side) / 14), float(b.cell.y / 14));
                                if (y == b.ny - 1) quad(flat, p + Y + out * .3, q + Y + out * .3, q + Y + out * .3 + V3(0, 1, 0), p + Y + out * .3 + V3(0, 1, 0), b.wall * .5f);
                                continue;
                            }
                            const float shade = .65f + .12f * f;
                            quad(flat, p, q, q + Y, p + Y, b.wall * shade);
                            auto panel = [&](double a, double w, double lo, double hi, glm::vec3 col) { // window or door
                                const V3 s = p + side * a + out * .06, e = s + side * w;
                                quad(flat, s + Y * lo, e + Y * lo, e + Y * hi, s + Y * hi, col);
                            };
                            if (y == 0 && f == 0 && x == 0) panel(.4, .25, 0, .7, {.28f, .16f, .08f});
                            else {
                                panel(.2, .6, .28, .78, {.9f, .9f, .88f});
                                panel(.24, .52, .32, .74, {.1f, .17f, .25f});
                                panel(.49, .02, .32, .74, {.9f, .9f, .88f});
                            }
                        }
                        if (b.has(x, y + 1, z)) continue;
                        if (!b.house) {
                            quad(flat, o + Y, o + Y + X, o + Y + X + Z, o + Y + Z, b.wall * .42f);
                            if ((x * 7 + z * 3) % 5 == 1) { // rooftop plant
                                const V3 m = o + Y + X * .3 + Z * .3, u(b.cell.x * .4, 0, 0), h(0, 1.8, 0), w(0, 0, b.cell.z * .4);
                                quad(flat, m + h, m + u + h, m + u + w + h, m + w + h, glm::vec3(.55f));
                                quad(flat, m + w, m + u + w, m + u + w + h, m + w + h, glm::vec3(.4f));
                                quad(flat, m, m + u, m + u + h, m + h, glm::vec3(.46f));
                            }
                            continue;
                        }
                        // pitched tiled roof with eaves
                        const double rise = b.cell.y * .95;
                        const bool south = z == 0;
                        const V3 eave = o + Y + V3(0, 0, south ? -.5 : b.cell.z + .5), ridge = o + Y + V3(0, rise, south ? b.cell.z : 0);
                        for (int row = 0; row < 5; ++row) {
                            const V3 lo = glm::mix(eave, ridge, row / 5.0), hi = glm::mix(eave, ridge, (row + 1) / 5.0);
                            quad(flat, lo, lo + X, hi + X, hi, b.roof * (row % 2 ? .82f : 1.f) * (south ? 1.f : .75f));
                        }
                        for (double end : {0.0, 1.0})
                            if ((end == 0 && x == 0) || (end == 1 && x == b.nx - 1)) {
                                const V3 g = o + Y + X * end;
                                quad(flat, g + V3(0, 0, south ? 0 : b.cell.z), g + V3(0, 0, south ? b.cell.z : 0), ridge + X * end, ridge + X * end, b.wall * .7f);
                            }
                        if (south && x == 1) quad(flat, ridge + V3(1, -1, -1), ridge + V3(2, -1, -1), ridge + V3(2, 1.2, -1), ridge + V3(1, 1.2, -1), {.45f, .2f, .15f});
                    }
            if (!lean) continue;
            const Q q = lean->turn(); // tilt the detached section about its hinge
            const V3 hinge = lean->pivot() - eye;
            std::vector<Vertex>* out[2]{&facade, &flat};
            for (int k = 0; k < 2; ++k)
                for (size_t i = from[k]; i < out[k]->size(); ++i) {
                    Vertex& vertex = (*out[k])[i];
                    auto& [p, n, uv] = vertex;
                    p = glm::vec3(hinge + q * (V3(p) - hinge));
                    n = glm::vec3(q * V3(n));
                }
        }
        for (const auto& d : debris) { // torn-off chunks
            V3 p[8];
            for (int i = 0; i < 8; ++i) p[i] = d.pos + d.rot * (d.half * V3(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1));
            const int f[6][4] = {{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};
            for (int i = 0; i < 6; ++i) quad(flat, p[f[i][0]], p[f[i][1]], p[f[i][3 - 1]], p[f[i][3]], d.col * (.7f + .08f * i));
        }
    }
    void build(int map) {
        clear();
        std::mt19937 rng(map + 11);
        auto r = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); };
        auto grey = [&] { const float g = float(r(.45, .85)); return glm::vec3(g, g * .97f, g * .92f); };
        add(600, 180, 220, 50, 18, false, grey());
        add(850, 140, 12, 12, 48, false, grey());
        for (int i = 0; i < 4; ++i) add(1000 + i * 90, 170, 60, 50, 16, false, grey());
        add(380, 120, 36, 24, 9, false, {.7f, .2f, .15f});
        if (map == 6) // metropolis: dense rows of towers to fly between
            for (int i = 0; i < 30; ++i)
                for (double side : {-1.0, 1.0})
                    for (int row = 0; row < 4; ++row) {
                        const double x = -1900 + i * 160 + r(-20, 20), z = side * (240 + row * 130 + r(-15, 15));
                        if (r(0, 1) < .85) add(x, z, r(26, 46), r(26, 46), r(50, 190), false, grey());
                    }
        if (map == 0) { // city blocks between the streets
            for (int i = 0; i < 22; ++i)
                for (double side : {-1.0, 1.0})
                    for (int row = 0; row < 3; ++row) {
                        const double x = -1700 + i * 250 + r(-30, 30), z = side * (330 + row * 190 + r(-20, 20));
                        if (r(0, 1) < .8) add(x, z, r(24, 44), r(24, 44), r(20, 110), false, grey());
                    }
            return;
        }
        const glm::vec3 walls[] = {{.88f, .82f, .68f}, {.75f, .4f, .3f}, {.9f, .9f, .88f}, {.55f, .65f, .72f}};
        const glm::vec3 roofs[] = {{.55f, .16f, .1f}, {.2f, .2f, .24f}, {.4f, .22f, .12f}};
        for (int village = 0; village < 6; ++village) {
            const double cx = -900 + village * 800, cz = (village % 2 ? 1 : -1) * 260;
            for (int i = 0; i < 14; ++i)
                add(cx + (i % 7) * 26 + r(-4, 4), cz + (i / 7) * 34 + r(-4, 4), r(10, 14), r(9, 11), r(6, 7.5), true,
                    walls[int(r(0, 3.99))], roofs[int(r(0, 2.99))]);
        }
    }
};
}
