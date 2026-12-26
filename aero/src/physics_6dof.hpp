#pragma once
#include <functional>
#include "math_isa.hpp"

namespace ac {
// World: Y up. Body: +x forward, +y up, +z right.
struct State {
    V3 pos{0, 1000, 0}, vel{120, 0, 0}, omega{0};
    Q att{1, 0, 0, 0};
};
struct Loads { V3 forceBody{0}, momentBody{0}; };
using LoadFn = std::function<Loads(const State&)>;

struct RigidBody {
    double mass = 65000.0;
    V3 inertia{1.3e6, 4.3e6, 3.2e6}; // roll (x), yaw (y), pitch (z)
    State s;
    double loadFactor = 1.0;
    void step(double dt, const LoadFn& loads); // RK4
};
}
