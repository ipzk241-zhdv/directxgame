#pragma once
#include <DX3D/Math/Vec3d.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Simulator::Kepler {
    inline bool finiteVector(const dx3d::Vec3d& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }

    // Universal-variable f/g propagation. Inputs/outputs are relative Cartesian
    // states. Failure never changes the caller's state. Forward time only.
    inline bool propagateUniversal(dx3d::Vec3d& position, dx3d::Vec3d& velocity, double mu, double dt) {
        if (!finiteVector(position) || !finiteVector(velocity) || !std::isfinite(mu)
            || mu <= 0 || !std::isfinite(dt) || dt < 0) return false;
        const double r0 = position.magnitude();
        if (!(r0 > 0) || !std::isfinite(r0)) return false;
        if (dt == 0) return true;
        const double v2 = velocity.sqrMagnitude(), rootMu = std::sqrt(mu);
        const double alpha = 2 / r0 - v2 / mu;
        const double radial = dx3d::Vec3d::Dot(position, velocity) / rootMu;
        const double h2 = dx3d::Vec3d::Cross(position, velocity).sqrMagnitude();
        // A point-mass radial impact is singular, not an orbit through the centre.
        // Limit radial steps conservatively so no accepted interval can halve r.
        if (h2 <= 1e-12 * r0 * r0 * v2) {
            const double bound = std::sqrt(v2 + 2 * mu / r0);
            if (dt > r0 / (2 * bound)) return false;
        }
        if (alpha > 0 && h2 > 1e-12 * r0 * r0 * v2) {
            const double period = 6.28318530717958647692 / (rootMu * std::pow(alpha, 1.5));
            if (std::isfinite(period) && period > 0) dt = std::fmod(dt, period);
        }
        const double target = rootMu * dt;
        if (!std::isfinite(target) || !std::isfinite(alpha) || !std::isfinite(radial)) return false;
        auto stumpff = [](double z, double& c, double& s) {
            if (std::abs(z) < 0.1) {
                c = 0.5; s = 1.0 / 6.0;
                double ct = c, st = s;
                for (int k = 1; k < 12; ++k) {
                    ct *= -z / ((2.0*k+1)*(2.0*k+2));
                    st *= -z / ((2.0*k+2)*(2.0*k+3));
                    c += ct; s += st;
                }
            } else if (z > 0) {
                const double x = std::sqrt(z);
                c = (1-std::cos(x))/z; s = (x-std::sin(x))/(x*x*x);
            } else {
                const double x = std::sqrt(-z);
                c = (std::cosh(x)-1)/(-z); s = (std::sinh(x)-x)/(x*x*x);
            }
        };
        auto timeOf = [&](double chi) {
            const double z = alpha * chi * chi;
            if (!std::isfinite(z) || z < -490000) return std::numeric_limits<double>::infinity();
            double c, s; stumpff(z,c,s);
            return radial*chi*chi*c + (1-alpha*r0)*chi*chi*chi*s + r0*chi;
        };
        double low = 0, high = std::max(1.0, target/r0);
        for (int i = 0; i < 128 && timeOf(high) < target; ++i) high *= 2;
        if (!(timeOf(high) >= target)) return false;
        for (int i = 0; i < 120; ++i) {
            const double mid = low + (high-low)*0.5;
            if (timeOf(mid) < target) low = mid; else high = mid;
        }
        const double chi = low + (high-low)*0.5;
        if (std::abs(timeOf(chi)-target) > 1e-11*std::max(1.0,target)) return false;
        double c,s; stumpff(alpha*chi*chi,c,s);
        const double f = 1-chi*chi*c/r0, g = dt-chi*chi*chi*s/rootMu;
        const auto nextPosition = position*f + velocity*g;
        const double r = nextPosition.magnitude();
        if (!(r > 0) || !std::isfinite(r)) return false;
        const double fdot = rootMu/(r*r0)*(alpha*chi*chi*chi*s-chi);
        const double gdot = 1-chi*chi*c/r;
        const auto nextVelocity = position*fdot + velocity*gdot;
        if (!finiteVector(nextPosition) || !finiteVector(nextVelocity)) return false;
        position = nextPosition; velocity = nextVelocity;
        return true;
    }
}
