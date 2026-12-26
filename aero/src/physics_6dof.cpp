#include "physics_6dof.hpp"

namespace ac {
namespace {
struct Deriv { V3 dp, dv, dw; Q dq; };

State advance(const State& s, const Deriv& d, double h) {
    State r;
    r.pos = s.pos + d.dp * h;
    r.vel = s.vel + d.dv * h;
    r.omega = s.omega + d.dw * h;
    r.att = glm::normalize(Q(s.att.w + d.dq.w * h, s.att.x + d.dq.x * h,
                             s.att.y + d.dq.y * h, s.att.z + d.dq.z * h));
    return r;
}
}

void RigidBody::step(double dt, const LoadFn& loads) {
    auto f = [&](const State& x) {
        const Loads L = loads(x);
        const Q w(0.0, x.omega.x, x.omega.y, x.omega.z);
        Deriv d;
        d.dp = x.vel;
        d.dv = (x.att * L.forceBody) / mass + V3(0, -G0, 0);
        d.dw = (L.momentBody - glm::cross(x.omega, inertia * x.omega)) / inertia;
        const Q q = x.att * w;
        d.dq = Q(0.5 * q.w, 0.5 * q.x, 0.5 * q.y, 0.5 * q.z);
        return d;
    };
    loadFactor = loads(s).forceBody.y / (mass * G0);
    const Deriv a = f(s), b = f(advance(s, a, dt / 2)), c = f(advance(s, b, dt / 2)),
                d = f(advance(s, c, dt));
    State n = advance(s, a, dt / 6);
    n = advance(n, b, dt / 3);
    n = advance(n, c, dt / 3);
    s = advance(n, d, dt / 6);
}
}
