#pragma once
#include <vector>
#include "physics_6dof.hpp"
#include "spec.hpp"

namespace ac {
enum class Surface { Wing, HTail, VTail };
struct Panel {
    V3 r, n;                    // position and normal, body frame
    double area, incidence;
    Surface surface;
    double aileron, flap;       // aileron sign, flap effectiveness
};
struct Controls {
    double elevator = 0, aileron = 0, rudder = 0, trim = 0, flaps = 0, throttle = 0.55;
    bool leftEngineFailed = false;
    double reverse = 0, spoiler = 0; // 0..1 deployed
};
class Aircraft {
public:
    explicit Aircraft(const Spec& spec = FLEET[0]);
    Spec spec;
    void updateEngines(double dt, const Controls& c);
    Loads loads(const State& s, const Controls& c, V3 windWorld = V3(0)) const;
    double health[2]{1, 1}; // left, right wing
    double spool[2]{0.55, 0.55};
    std::vector<Panel> panels;
};
}
