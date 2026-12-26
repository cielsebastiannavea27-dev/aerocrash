#pragma once
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace ac {
using V3 = glm::dvec3;
using Q = glm::dquat;
inline constexpr double G0 = 9.80665, R_AIR = 287.05287, PI = 3.14159265358979323846;
inline double rad(double d) { return d * PI / 180.0; }

struct Atmosphere { double T, p, rho, a; };

// ISA to 32 km (geopotential ~ geometric). rh = relative humidity 0..1.
inline Atmosphere isa(double h, double rh = 0.0) {
    h = std::clamp(h, -500.0, 32000.0);
    double T, p;
    if (h <= 11000.0) {
        T = 288.15 - 0.0065 * h;
        p = 101325.0 * std::pow(T / 288.15, G0 / (R_AIR * 0.0065));
    } else if (h <= 20000.0) {
        T = 216.65;
        p = 22632.06 * std::exp(-G0 * (h - 11000.0) / (R_AIR * T));
    } else {
        T = 216.65 + 0.001 * (h - 20000.0);
        p = 5474.89 * std::pow(T / 216.65, -G0 / (R_AIR * 0.001));
    }
    const double tc = T - 273.15;
    const double pv = rh * 610.94 * std::exp(17.625 * tc / (tc + 243.04));
    const double Tv = T / (1.0 - 0.378 * std::min(pv / p, 0.5));
    return {T, p, p / (R_AIR * Tv), std::sqrt(1.4 * R_AIR * T)};
}
}
