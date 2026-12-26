#include "landing_gear_tires.hpp"
#include "terrain.hpp"

namespace ac {
V3 LandingGear::wheel(int i) const {
    return k * (i == 0 ? V3(14, -3.8, 0) : V3(-2, -3.8, i == 1 ? -2.9 : 2.9));
}

void LandingGear::add(Loads& L, const State& s, double steer, double brake, double mu) const {
    if (!down) return;
    const Atmosphere atm = isa(s.pos.y);
    const V3 v = glm::conjugate(s.att) * s.vel;
    L.forceBody -= v * (0.5 * atm.rho * glm::length(v) * 125.0 * k * k * 0.015); // gear drag
    const double fade = std::clamp(1.0 - (brakeTemp - 700.0) / 500.0, 0.3, 1.0);

    for (int i = 0; i < 3; ++i) {
        if (broken[i]) continue;
        const V3 r = wheel(i), p = s.pos + s.att * r;
        const double x = terrain.height(p.x, p.z) - p.y;
        if (x <= 0.0) continue;
        const V3 vc = s.vel + s.att * glm::cross(s.omega, r);
        const double ks = (i == 0 ? 3.0e5 : 9.5e5) * mf / k, c = (i == 0 ? 6.0e4 : 2.0e5) * mf / std::sqrt(k);
        const double N = std::max(0.0, ks * x * (1.0 + 3.0 * x * x / (k * k)) - c * vc.y);

        V3 fwd = s.att * V3(1, 0, 0);
        fwd.y = 0;
        if (glm::length(fwd) < 1e-6) continue;
        fwd = glm::normalize(fwd);
        if (i == 0) { // nosewheel steering fades out with speed
            const double a = -steer * rad(60) / (1.0 + glm::length(s.vel) / 8.0);
            fwd = glm::angleAxis(a, V3(0, 1, 0)) * fwd;
        }
        const V3 side = glm::cross(fwd, V3(0, 1, 0));
        const double vl = glm::dot(vc, fwd), vs = glm::dot(vc, side);
        const double slip = std::atan2(vs, std::abs(vl) + 1.0);
        double fs = -mu * N * std::sin(1.4 * std::atan(8.0 * slip));
        double fl = -N * (0.015 + (i == 0 ? 0.0 : brake * mu * 0.8 * fade)) * std::tanh(vl / 0.3);
        const double total = std::hypot(fl, fs), limit = mu * N;
        if (total > limit && total > 0) { fl *= limit / total; fs *= limit / total; }

        const V3 F = glm::conjugate(s.att) * (V3(0, N, 0) + fwd * fl + side * fs);
        L.forceBody += F;
        L.momentBody += glm::cross(r, F);
    }
}

void LandingGear::update(double dt, const State& s, double brake, double mu) {
    for (int i = 0; i < 3; ++i) {
        const V3 r = wheel(i);
        const V3 at = s.pos + s.att * r;
        const double x = terrain.height(at.x, at.z) - at.y;
        const V3 vc = s.vel + s.att * glm::cross(s.omega, r);
        const bool touching = down && !broken[i] && x > 0.0;
        // Collapse: over 900 fpm at touchdown, or strut bottomed out
        const V3 right = s.att * V3(0, 0, 1);
        const double sideways = std::abs(glm::dot(vc, right)); // landing crabbed or skidding snaps a leg
        if (touching && ((!contact[i] && vc.y < -4.6) || x > 0.7 * k || (i > 0 && sideways > 11.0))) broken[i] = true;
        if (touching && !contact[i]) bounceVel[i] += std::min(-vc.y, 4.5) * 1.1; // strut takes the hit
        const double h = std::min(dt, .02);
        bounceVel[i] += (-bounce[i] * 110.0 - bounceVel[i] * 7.0) * h;
        bounce[i] = std::clamp(bounce[i] + bounceVel[i] * h, -.25, .55);
        contact[i] = touching && !broken[i];
        if (contact[i] && i > 0) // friction work into brake heat sink
            brakeTemp += brake * mu * 0.8 * 280000.0 * std::hypot(vc.x, vc.z) * dt / 300000.0; // per unit mass, so valid for every type
    }
    brakeTemp -= (brakeTemp - 15.0) * dt / 600.0;
}
}
