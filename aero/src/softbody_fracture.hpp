#pragma once
#include <array>
#include <vector>
#include "physics_6dof.hpp"

namespace ac {
struct Node { V3 rest, pos, prev; };
enum Segment { CENTER, NOSE, TAIL, LEFT_IN, LEFT_OUT, RIGHT_IN, RIGHT_OUT };
inline Segment segmentOf(V3 p) {
    if (p.x < -8.2) return TAIL;
    if (std::abs(p.z) > 12) return p.z < 0 ? LEFT_OUT : RIGHT_OUT;
    if (std::abs(p.z) > 5.5) return p.z < 0 ? LEFT_IN : RIGHT_IN;
    return p.x > 10.9 ? NOSE : CENTER;
}
struct Impact { V3 pos, vel; double speed; Segment segment; };
struct Beam { int a, b; double length, strain; bool broken; };

// Beam-node airframe. Attached: follows the rigid body with wing flex.
// Wrecked: position-based soft body in world space with plasticity and fracture.
class Airframe {
public:
    explicit Airframe(double size = 1.0);
    double scale = 1.0;
    void reset();
    void follow(const State& s, double loadFactor, double dt);
    void wreck(const State& s);
    void step(double dt);
    bool touchesGround() const;
    bool overstressed(double n) const { return n > 3.75 || n < -1.5; }
    void snapWings();
    int pieces() const;
    V3 centroid() const;
    bool wrecked = false;
    std::vector<Impact> impacts; // consumed by the effects system
    void fracture(const Node& at, V3 vel, double speed);
    std::vector<Node> nodes;
    std::vector<Beam> beams;
    std::vector<std::pair<double, int>> cracks; // {seconds left, beam}: breaks spread, not all at once
    std::vector<V3> scrapes;                    // contact points dragging along the ground this step
    bool snapped = false;
    void detach(double x) { // fuselage comes apart at body station x
        for (auto& b : beams)
            if ((nodes[b.a].rest.x - x) * (nodes[b.b].rest.x - x) < 0) b.broken = true;
    }
private:
    using Section = std::array<V3, 4>;
    void link(int a, int b);
    void tube(const std::vector<Section>& sections, bool attach);
    double flex = 0, flexRate = 0;
    int fuselageNodes = 0;
};
}
