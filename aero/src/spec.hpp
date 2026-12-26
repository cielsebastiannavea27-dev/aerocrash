#pragma once
namespace ac {
// mass = flight weight used by the physics (about 80% of MTOW). SI units.
struct Spec { const char *name, *id; double mass, length, span, area, thrust, mtow; int engines; bool airbus, prop; };
inline constexpr Spec FLEET[] = {
    {"Boeing 737-800", "b738", 63200, 39.47, 35.8, 125, 243e3, 79000, 2, false, false},
    {"Airbus A320-200", "a320", 62400, 37.57, 35.8, 122.6, 240e3, 78000, 2, true, false},
    {"Boeing 777-300", "b773", 239500, 73.86, 60.9, 427.8, 872e3, 299370, 2, false, false},
    {"Boeing 747-400", "b744", 318200, 70.67, 64.9, 525, 1128e3, 397800, 4, false, false},
    {"Airbus A380-800", "a380", 460000, 72.72, 79.8, 845, 1244e3, 575000, 4, true, false},
    {"ATR 42-600", "atr42", 14900, 22.67, 24.57, 54.5, 60e3, 18600, 2, false, true},
    {"Boeing 787-8", "b788", 182400, 56.7, 60.1, 377, 640e3, 228000, 2, false, false},
    {"Airbus A330-300", "a333", 193600, 63.66, 60.3, 361.6, 632e3, 242000, 2, true, false},
    {"Boeing 757-200", "b752", 92900, 47.32, 38.05, 185, 360e3, 116100, 2, false, false},
    {"CRJ-900", "crj900", 30700, 36.2, 24.9, 71.1, 129e3, 38330, 2, false, false}};
inline double scaleOf(const Spec& s) { return s.length / 39.47; }
}
