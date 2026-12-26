#pragma once
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>
namespace ac {
struct Terrain {
    struct Crater { double x, z, r, d; };
    std::vector<Crater> list;
    std::unordered_map<long long, std::vector<int>> grid, all; // all = uncapped, for the duplicate check
    double ox = 0, oz = 0; // random offset: new hills every flight
    static long long key(int i, int j) { return (static_cast<long long>(i) << 32) ^ static_cast<unsigned>(j); }
    static double smooth(double t) { t = std::clamp(t, 0.0, 1.0); return t * t * (3 - 2 * t); }
    void clear() { list.clear(); grid.clear(); all.clear(); }
    double hills(double x, double z) const {
        const double far = std::max(smooth((std::abs(z) - 900) / 700), smooth((std::max(-3200 - x, x - 5200)) / 700));
        if (far <= 0) return 0;
        const double a = x + ox, b = z + oz;
        return far * (80 + 70 * (std::sin(a * .0021) * std::sin(b * .0027) + .5 * std::sin(a * .0063 + b * .004) +
                                 .25 * std::sin(b * .013 - a * .009)));
    }
    // damage = 0..1 amount of exposed, scorched soil
    double height(double x, double z, float* damage = nullptr) const {
        double h = hills(x, z), dig = 0;
        const auto it = grid.find(key(int(std::floor(x / 16)), int(std::floor(z / 16))));
        if (it == grid.end()) return h;
        for (int i : it->second) {
            const Crater& c = list[i];
            const double q = std::hypot(x - c.x, z - c.z) / c.r;
            if (q >= 1.5) continue;
            dig = std::min(dig, q < 1 ? -c.d * (1 - q * q) : 0.0);
            if (q > .8) h += c.d * .12 * std::max(0.0, 1 - std::abs(q - 1.1) / .35); // thrown-up rim
            if (damage) *damage = std::max(*damage, float(smooth((1.45 - q) * 1.6)));
        }
        return h + dig;
    }
    void add(double x, double z, double r, double d) {
        if (list.size() >= 2500 || !std::isfinite(x + z + r + d) || std::abs(x) > 1e6 || std::abs(z) > 1e6) return;
        // Only check craters in this grid cell: scanning all of them froze the game during a breakup.
        if (const auto it = all.find(key(int(std::floor(x / 16)), int(std::floor(z / 16)))); it != all.end()) {
            for (int i : it->second)
                if (std::hypot(x - list[i].x, z - list[i].z) < list[i].r * .6 && list[i].d >= d * .8) return;
        }
        const int id = int(list.size());
        list.push_back({x, z, r, d});
        for (int i = int(std::floor((x - r * 1.5) / 16)); i <= int(std::floor((x + r * 1.5) / 16)); ++i)
            for (int j = int(std::floor((z - r * 1.5) / 16)); j <= int(std::floor((z + r * 1.5) / 16)); ++j)
                {
                    all[key(i, j)].push_back(id);
                    if (auto& cell = grid[key(i, j)]; cell.size() < 14) cell.push_back(id);
                }
    }
};
inline Terrain terrain;
}
