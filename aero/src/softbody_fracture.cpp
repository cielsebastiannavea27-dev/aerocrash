#include "softbody_fracture.hpp"
#include <cstdlib>
#include <numeric>
#include "terrain.hpp"

namespace ac {
Airframe::Airframe(double size) : scale(size) {
    std::vector<Section> body;
    for (int i = 0; i <= 12; ++i) {
        const double x = 19.0 - i * 3.2, r = (i == 0 || i == 12) ? 0.5 : 1.9;
        body.push_back({V3(x, r, r), V3(x, r, -r), V3(x, -r, -r), V3(x, -r, r)});
    }
    tube(body, false);
    fuselageNodes = static_cast<int>(nodes.size());

    auto surface = [&](V3 root, V3 tip, double c0, double c1, V3 thick, int n) {
        std::vector<Section> s;
        for (int i = 0; i <= n; ++i) {
            const double t = double(i) / n, c = glm::mix(c0, c1, t) / 2;
            const V3 m = glm::mix(root, tip, t), x(c, 0, 0), h = thick * (1.0 - 0.6 * t);
            s.push_back({m + x + h, m - x + h, m - x - h, m + x - h});
        }
        tube(s, true);
    };
    for (double z : {-1.0, 1.0}) {
        surface({0, -1, 2.2 * z}, {-7, 0.8, 17.9 * z}, 6.5, 1.8, {0, 0.4, 0}, 7);
        surface({-16, 0.5, 1.2 * z}, {-19, 1, 7 * z}, 3.5, 1.4, {0, 0.2, 0}, 3);
    }
    surface({-15, 2.2, 0}, {-19.5, 9, 0}, 5.5, 2.0, {0, 0, 0.25}, 3);
    for (auto& n : nodes) n.rest *= scale;
    for (auto& b : beams) b.length *= scale;
    reset();
}

void Airframe::link(int a, int b) {
    beams.push_back({a, b, glm::distance(nodes[a].rest, nodes[b].rest), 0.0, false});
}

void Airframe::tube(const std::vector<Section>& sections, bool attach) {
    const int first = static_cast<int>(nodes.size());
    for (const auto& s : sections)
        for (const V3& p : s) nodes.push_back({p, p, p});
    for (int i = 0; i < static_cast<int>(sections.size()); ++i) {
        const int o = first + 4 * i;
        for (int a = 0; a < 4; ++a)
            for (int b = a + 1; b < 4; ++b) link(o + a, o + b);
        if (i + 1 < static_cast<int>(sections.size()))
            for (int a = 0; a < 4; ++a)
                for (int b = 0; b < 4; ++b)
                    if ((a + 2) % 4 != b) link(o + a, o + 4 + b);
    }
    if (!attach) return;
    for (int a = first; a < first + 4; ++a) { // bolt root to 4 nearest fuselage nodes
        std::vector<int> ids(fuselageNodes);
        std::iota(ids.begin(), ids.end(), 0);
        std::partial_sort(ids.begin(), ids.begin() + 4, ids.end(), [&](int i, int j) {
            return glm::distance(nodes[i].rest, nodes[a].rest) < glm::distance(nodes[j].rest, nodes[a].rest);
        });
        for (int k = 0; k < 4; ++k) link(a, ids[k]);
    }
}

void Airframe::reset() {
    wrecked = false;
    impacts.clear();
    flex = flexRate = 0;
    for (auto& n : nodes) n.pos = n.prev = n.rest;
    for (auto& b : beams) {
        b.length = glm::distance(nodes[b.a].rest, nodes[b.b].rest);
        b.strain = 0;
        b.broken = false;
    }
}

void Airframe::follow(const State& s, double n, double dt) {
    constexpr double w = 2 * PI * 1.8, zeta = 0.08;
    flexRate += (w * w * (0.7 * n - flex) - 2 * zeta * w * flexRate) * dt;
    flex += flexRate * dt;
    for (auto& node : nodes) {
        const double t = std::max(std::abs(node.rest.z) / scale - 2.0, 0.0) / 16.0;
        node.pos = node.prev = s.pos + s.att * (node.rest + V3(0, flex * scale * t * t, 0));
    }
}

void Airframe::wreck(const State& s) {
    cracks.clear();
    wrecked = true;
    constexpr double dt = 1.0 / 240.0;
    for (auto& n : nodes) {
        const V3 v = s.vel + s.att * glm::cross(s.omega, n.rest);
        n.prev = n.pos - v * dt;
    }
}

// Break the lattice along a random plane through the struck point.
void Airframe::fracture(const Node& at, V3 vel, double speed) {
    for (const auto& i : impacts)
        if (glm::distance(i.pos, at.pos) < 8.0 * scale) return;
    const V3 normal = glm::normalize(V3(1.0, (std::rand() % 101 - 50) / 100.0, (std::rand() % 101 - 50) / 60.0));
    const V3 origin = at.rest - normal * (scale * (1.0 + std::rand() % 4));
    for (auto& b : beams) {
        const V3 p = nodes[b.a].rest, q = nodes[b.b].rest;
        if (glm::dot(p - origin, normal) * glm::dot(q - origin, normal) < 0 &&
            glm::distance((p + q) * 0.5, at.rest) < std::min(speed, 20.0) * 0.6 * scale) {
            // the tear starts at the impact and runs outward; harder hits tear faster
            const double reach = glm::distance((p + q) * 0.5, at.rest) / scale;
            cracks.push_back({reach * 3.0 / std::max(speed, 8.0) + (std::rand() % 100) / 90.0, int(&b - beams.data())});
        }
    }
    impacts.push_back({at.pos, vel, speed, segmentOf(at.rest / scale)});
}

void Airframe::snapWings() { // each wing fails at a random span station
    for (double side : {-1.0, 1.0}) {
        const double z = side * scale * (3.0 + std::rand() % 100 / 10.0);
        for (auto& b : beams)
            if ((nodes[b.a].rest.z - z) * (nodes[b.b].rest.z - z) < 0) b.broken = true;
        for (const auto& n : nodes)
            if (std::abs(n.rest.z - z) < 1.5 * scale) { impacts.push_back({n.pos, V3(0), 10, CENTER}); break; }
    }
}

bool Airframe::touchesGround() const {
    return std::any_of(nodes.begin(), nodes.end(), [](const Node& n) { return n.pos.y <= terrain.height(n.pos.x, n.pos.z); });
}

void Airframe::step(double dt) {
    scrapes.clear();
    for (auto& k : cracks)
        if ((k.first -= dt) <= 0 && k.second < int(beams.size()) && !beams[k.second].broken) {
            beams[k.second].broken = true;
            snapped = true;
        }
    std::erase_if(cracks, [](const auto& k) { return k.first <= 0; });
    for (auto& n : nodes) {
        // a blown-up node (NaN or runaway speed) would poison the whole wreck
        if (!std::isfinite(n.pos.x + n.pos.y + n.pos.z + n.prev.x + n.prev.y + n.prev.z)) n.pos = n.prev = V3(0, 1, 0);
        else if (glm::distance(n.pos, n.prev) > 400 * dt) n.prev = n.pos - glm::normalize(n.pos - n.prev) * (400 * dt);
        const V3 p = n.pos;
        n.pos += (n.pos - n.prev) * 0.9995 + V3(0, -G0 * dt * dt, 0);
        n.prev = p;
    }
    auto ground = [&] {
        for (auto& n : nodes) {
            const double floor = terrain.height(n.pos.x, n.pos.z);
            if (n.pos.y >= floor) continue;
            if (scrapes.size() < 10 && std::hypot(n.pos.x - n.prev.x, n.pos.z - n.prev.z) > 7 * dt) scrapes.push_back(V3(n.pos.x, floor, n.pos.z));
            const V3 vel = (n.pos - n.prev) / dt;
            const double sink = -vel.y;
            if (sink > 5.0) fracture(n, vel, sink);
            if (sink > 7.0) terrain.add(n.pos.x, n.pos.z, std::min(3 + sink * .25, 13.0), std::min(.4 + sink * .07, 3.5)); // crater
            else if (std::hypot(vel.x, vel.z) > 6) terrain.add(n.pos.x, n.pos.z, 2.6, .35); // scour
            // swept contact: find where this step's path crossed the plane
            n.pos.y = floor;
            V3 slide = n.pos - n.prev;
            slide.y = 0;
            const double len = glm::length(slide), grip = 0.6 * G0 * dt * dt;
            n.prev = n.pos - (len > grip ? slide * (1.0 - grip / len) : V3(0));
        }
    };
    ground();
    for (int it = 0; it < 8; ++it) {
        for (auto& b : beams) {
            if (b.broken) continue;
            V3& a = nodes[b.a].pos;
            V3& c = nodes[b.b].pos;
            const V3 d = c - a;
            const double len = glm::length(d);
            if (len < 1e-6) continue;
            if (it == 0) {
                b.strain = (len - b.length) / b.length;
                if (std::abs(b.strain) > 0.07) { b.broken = true; continue; }
                if (std::abs(b.strain) > 0.015) // permanent bending
                    b.length += (len - b.length) * 0.15;
            }
            const V3 fix = d * (0.5 * (len - b.length) / len);
            a += fix;
            c -= fix;
        }
        ground();
    }
}

int Airframe::pieces() const {
    std::vector<int> root(nodes.size());
    std::iota(root.begin(), root.end(), 0);
    auto find = [&](int i) {
        while (root[i] != i) i = root[i] = root[root[i]];
        return i;
    };
    for (const auto& b : beams)
        if (!b.broken) root[find(b.a)] = find(b.b);
    int count = 0;
    for (int i = 0; i < static_cast<int>(root.size()); ++i) count += find(i) == i;
    return count;
}

V3 Airframe::centroid() const {
    V3 c(0);
    for (const auto& n : nodes) c += n.pos;
    return c / double(nodes.size());
}
}
