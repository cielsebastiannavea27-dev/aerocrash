#pragma once
#include "physics_6dof.hpp"

namespace ac {
// Three oleo struts: 0 = nose, 1 = left main, 2 = right main.
struct LandingGear {
    bool down = true;
    bool broken[3]{}, contact[3]{};
    double bounce[3]{}, bounceVel[3]{}; // visible oleo travel
    double brakeTemp = 15.0; // deg C, average of both mains
    double k = 1.0, mf = 1.0; // size and mass relative to the 737
    V3 wheel(int i) const;
    bool onGround() const { return contact[0] || contact[1] || contact[2]; }
    void add(Loads& L, const State& s, double steer, double brake, double mu) const;
    void update(double dt, const State& s, double brake, double mu);
};
}
