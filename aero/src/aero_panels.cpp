#include "aero_panels.hpp"

namespace ac {
namespace {
constexpr double OSWALD = 0.8;
}

Aircraft::Aircraft(const Spec& sp) : spec(sp) {
    constexpr double SPAN = 35.8, AREA = 125.0;
    const double dih = rad(6);
    for (int side : {-1, 1})
        for (int i = 0; i < 8; ++i) { // 16 wing strips, tapered
            const double z = (i + 0.5) * SPAN / 16, area = AREA / 16 * (1.45 - 0.9 * (i + 0.5) / 8);
            panels.push_back({V3(-0.3, -0.8 + z * std::tan(dih), side * z),
                              V3(0, std::cos(dih), -side * std::sin(dih)), area, rad(4),
                              Surface::Wing, i >= 5 ? -double(side) : 0.0, i < 5 ? 1.0 : 0.0});
        }
    for (int side : {-1, 1})
        for (int i = 0; i < 3; ++i)
            panels.push_back({V3(-17, 0.5, side * (1.5 + 2.0 * i)), V3(0, 1, 0), 32.0 / 6,
                              rad(-2.7), Surface::HTail, 0, 0});
    for (int i = 0; i < 4; ++i)
        panels.push_back({V3(-17, 2.0 + 1.7 * i, 0), V3(0, 0, 1), 26.0 / 4, 0, Surface::VTail, 0, 0});
    for (auto& p : panels) { p.r *= scaleOf(sp); p.area *= sp.area / AREA; }
}

void Aircraft::updateEngines(double dt, const Controls& c) {
    for (int i = 0; i < 2; ++i) {
        const double target = health[i] < 0.8 || (i == 0 && c.leftEngineFailed) ? 0.0 : c.throttle;
        spool[i] += (target - spool[i]) * (1.0 - std::exp(-dt / 2.5));
    }
}

Loads Aircraft::loads(const State& s, const Controls& c, V3 wind) const {
    Loads out;
    const double k = scaleOf(spec), AREA = spec.area, SPAN = spec.span, ASPECT = SPAN * SPAN / AREA;
    const double size = AREA / 125.0;
    const Atmosphere atm = isa(s.pos.y);
    const V3 v = glm::conjugate(s.att) * (s.vel - wind);
    const double speed = glm::length(v), mach = speed / atm.a;
    const double bodyAlpha = std::atan2(-v.y, std::max(v.x, 1.0));
    const double pg = 1.0 / std::sqrt(1.0 - std::pow(std::min(mach, 0.7), 2));
    const double h = 16.0 * std::max(s.pos.y - 2.0, 0.5) / SPAN;
    const double groundEffect = h * h / (1.0 + h * h);

    for (const Panel& p : panels) {
        const V3 local = v + glm::cross(s.omega, p.r);
        const double u = local.x, w = glm::dot(local, p.n), V = std::hypot(u, w);
        if (V < 1.0) continue;
        double alpha = std::atan2(-w, u) + p.incidence;
        double camber = 0.0, cd = 0.008;
        if (p.surface == Surface::Wing) {
            camber = p.aileron * c.aileron * rad(9) + p.flap * c.flaps * rad(14);
            cd += p.flap * c.flaps * 0.06;
        } else if (p.surface == Surface::HTail) {
            alpha -= 0.35 * bodyAlpha; // downwash
            camber = -(c.elevator * rad(12) + c.trim * rad(6));
        } else {
            camber = -c.rudder * rad(14);
        }
        const double ae = alpha + camber;
        const double stall = rad(p.surface == Surface::Wing ? 16 : 18);
        const double k = std::clamp((std::abs(alpha + 0.4 * camber) - stall) / rad(6), 0.0, 1.0);
        const double slope = p.surface == Surface::Wing ? 5.0 : 4.0;
        const double cl = (1 - k) * slope * pg * ae + k * std::sin(2 * ae);
        cd += cl * cl / (PI * OSWALD * ASPECT) * (p.surface == Surface::Wing ? groundEffect : 1.0);
        cd += k * 1.2 * std::pow(std::sin(ae), 2);
        if (mach > 0.82) cd += 20.0 * std::pow(mach - 0.82, 4);

        const double qS = 0.5 * atm.rho * V * V * p.area * (p.surface == Surface::Wing ? health[p.r.z > 0] : 1.0);
        const V3 x(1, 0, 0);
        const V3 lift = (x * -w + p.n * u) / V, drag = -(x * u + p.n * w) / V;
        const V3 F = qS * (cl * lift + cd * drag);
        out.forceBody += F;
        out.momentBody += glm::cross(p.r, F);
    }
    // Fuselage drag, rate damping, Mach tuck
    if (speed > 1.0) out.forceBody -= v / speed * (0.5 * atm.rho * speed * speed * AREA * 0.06 * c.spoiler);
    if (speed > 1.0) out.forceBody -= v / speed * (0.5 * atm.rho * speed * speed * AREA * 0.022);
    const double damp = atm.rho * speed;
    out.momentBody -= V3(2e3, 8e3, 3e4) * (size * k * k) * damp * s.omega;
    out.momentBody.z -= std::max(mach - 0.86, 0.0) * 4.0e7 * size * k * atm.rho;

    const double thrustLapse = std::pow(atm.rho / 1.225, 0.7) * (1.0 - 0.25 * std::min(mach, 0.9));
    for (int i = 0; i < 2; ++i) {
        const V3 r = V3(1.0, -1.8, i == 0 ? -4.9 : 4.9) * k, F(spec.thrust / 2 * spool[i] * thrustLapse * (speed > 15 ? 1.0 - 1.45 * c.reverse : 1.0 - c.reverse), 0, 0);
        out.forceBody += F;
        out.momentBody += glm::cross(r, F);
    }
    return out;
}
}
