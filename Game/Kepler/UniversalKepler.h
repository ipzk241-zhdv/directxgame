#pragma once
#include <DX3D/Math/Vec3d.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace Simulator::Kepler {
	inline bool finiteVector(const dx3d::Vec3d& v) {
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	namespace detail {
		struct StumpffValues {
			double c;
			double s;
		};

		// C(z) and S(z) give one time-of-flight equation for all conic types.
		inline StumpffValues stumpff(double z) {
			// Near the parabolic limit, 1 - cos(x) and x - sin(x) lose precision.
			// Sum the series directly, starting with C(0) and S(0).
			if (std::abs(z) < 0.1) {
				double c = 0.5;
				double s = 1.0 / 6.0;
				double cTerm = c;
				double sTerm = s;
				for (int k = 1; k < 12; ++k) {
					cTerm *= -z / ((2.0 * k + 1) * (2.0 * k + 2));
					sTerm *= -z / ((2.0 * k + 2) * (2.0 * k + 3));
					c += cTerm;
					s += sTerm;
				}
				return { c, s };
			}

			if (z > 0) {
				const double x = std::sqrt(z);
				return { (1 - std::cos(x)) / z, (x - std::sin(x)) / (x * x * x) };
			}

			const double x = std::sqrt(-z);
			return { (std::cosh(x) - 1) / (-z), (std::sinh(x) - x) / (x * x * x) };
		}

		// Invert the universal Kepler equation for chi. Both sides are scaled
		// by sqrt(mu); the derivative with respect to chi is the orbital radius.
		inline bool solveUniversalAnomaly(double initialRadius, double alpha,
			double scaledRadialProduct, double targetTime, double& chi) {
			constexpr int maxBracketDoublings = 128;
			constexpr int bisectionSteps = 120;
			constexpr double timeTolerance = 1e-11;

			auto scaledTimeOfFlight = [&](double anomaly) {
				const double z = alpha * anomaly * anomaly;
				// Treat oversized trial anomalies as upper bounds without overflowing cosh/sinh.
				constexpr double maxHyperbolicArgument = 700.0;
				if (!std::isfinite(z) || z < -maxHyperbolicArgument * maxHyperbolicArgument)
					return std::numeric_limits<double>::infinity();

				const auto [c, s] = stumpff(z);
				return scaledRadialProduct * anomaly * anomaly * c
					+ (1 - alpha * initialRadius) * anomaly * anomaly * anomaly * s
					+ initialRadius * anomaly;
			};

			// Forward propagation has chi >= 0. Expand until the interval
			// brackets the requested time, then bisect the monotone function.
			double low = 0;
			double high = std::max(1.0, targetTime / initialRadius);
			for (int i = 0; i < maxBracketDoublings && scaledTimeOfFlight(high) < targetTime; ++i)
				high *= 2;
			if (!(scaledTimeOfFlight(high) >= targetTime)) return false;

			for (int i = 0; i < bisectionSteps; ++i) {
				const double mid = low + (high - low) * 0.5;
				if (scaledTimeOfFlight(mid) < targetTime) low = mid;
				else high = mid;
			}

			chi = low + (high - low) * 0.5;
			const double residual = std::abs(scaledTimeOfFlight(chi) - targetTime);
			if (residual > timeTolerance * std::max(1.0, targetTime)) return false;
			return true;
		}
	}

	// Propagate an attractor-relative Cartesian state by dt using gravitational
	// parameter mu. Forward time only; failure leaves both input vectors intact.
	inline bool propagateUniversal(dx3d::Vec3d& position, dx3d::Vec3d& velocity, double mu, double dt) {
		if (!finiteVector(position) || !finiteVector(velocity) || !std::isfinite(mu)
			|| mu <= 0 || !std::isfinite(dt) || dt < 0) return false;

		const double initialRadius = position.magnitude();
		if (!(initialRadius > 0) || !std::isfinite(initialRadius)) return false;
		if (dt == 0) return true;

		// alpha = 1/a: positive for ellipses, zero for parabolas, negative for escapes.
		const double speedSquared = velocity.sqrMagnitude();
		const double rootMu = std::sqrt(mu);
		const double alpha = 2 / initialRadius - speedSquared / mu;
		const double scaledRadialProduct = dx3d::Vec3d::Dot(position, velocity) / rootMu;
		const double angularMomentumSquared = dx3d::Vec3d::Cross(position, velocity).sqrMagnitude();
		const double radialThreshold = 1e-12 * initialRadius * initialRadius * speedSquared;

		// A radial impact is singular. Reject steps that could halve the radius;
		// only non-radial bound motion can safely skip whole revolutions.
		if (angularMomentumSquared <= radialThreshold) {
			const double speedBound = std::sqrt(speedSquared + 2 * mu / initialRadius);
			if (dt > initialRadius / (2 * speedBound)) return false;
		}
		if (alpha > 0 && angularMomentumSquared > radialThreshold) {
			const double period = 2 * std::numbers::pi / (rootMu * std::pow(alpha, 1.5));
			if (std::isfinite(period) && period > 0) dt = std::fmod(dt, period);
		}

		const double targetTime = rootMu * dt;
		if (!std::isfinite(targetTime) || !std::isfinite(alpha) || !std::isfinite(scaledRadialProduct))
			return false;
		double chi;
		if (!detail::solveUniversalAnomaly(initialRadius, alpha, scaledRadialProduct, targetTime, chi))
			return false;

		// Lagrange coefficients map the initial vectors to the new position.
		// Their time derivatives require the new radius, not the initial one.
		const auto [c, s] = detail::stumpff(alpha * chi * chi);
		const double f = 1 - chi * chi * c / initialRadius;
		const double g = dt - chi * chi * chi * s / rootMu;
		const auto nextPosition = position * f + velocity * g;
		const double nextRadius = nextPosition.magnitude();
		if (!(nextRadius > 0) || !std::isfinite(nextRadius)) return false;

		const double fDot = rootMu / (nextRadius * initialRadius) * (alpha * chi * chi * chi * s - chi);
		const double gDot = 1 - chi * chi * c / nextRadius;
		const auto nextVelocity = position * fDot + velocity * gDot;
		if (!finiteVector(nextPosition) || !finiteVector(nextVelocity)) return false;

		position = nextPosition;
		velocity = nextVelocity;
		return true;
	}
}
