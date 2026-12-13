#pragma once
#include <Game/Kepler/OrbitData.h>
#include <limits>
#include <cmath>
#include <numbers>
#include <algorithm>

namespace Simulator::Kepler
{
	constexpr double PI_2 = 2.0 * std::numbers::pi;

	inline double SolveKeplersEquationElliptical(double M, double e)
	{
		// Newton iteration: E - e sin(E) = M.
		double E = M;
		for (int i = 0; i < 15; ++i)
		{
			double dE = (E - e * std::sin(E) - M) / (1.0 - e * std::cos(E));
			E -= dE;
			if (std::abs(dE) < 1e-7) break;
		}
		return E;
	}

	inline double SolveKeplersEquationHyperbolic(double M, double e)
	{
		if (!std::isfinite(M) || !std::isfinite(e) || e <= 1.0)
			return std::numeric_limits<double>::quiet_NaN();
		if (M == 0.0) return 0.0;
		// H grows logarithmically with M. Starting Newton at H=M can
		// overflow sinh for perfectly valid distant escape trajectories.
		const double target = std::abs(M);
		double low = 0.0;
		double high = std::max(1.0, std::asinh(target / e) + 1.0);
		while (e * std::sinh(high) - high < target) high *= 2.0;
		for (int i = 0; i < 100; ++i) {
			const double mid = low + (high - low) * 0.5;
			if (e * std::sinh(mid) - mid < target) low = mid;
			else high = mid;
		}
		return std::copysign(low + (high - low) * 0.5, M);
	}

	inline dx3d::Vec3d GetCentralPositionAtEccentricAnomaly(const OrbitData& d, double eccentricAnomaly)
	{
		if (d.Eccentricity < 1.0)
		{
			dx3d::Vec3d r(
				std::sin(eccentricAnomaly) * d.SemiMinorAxis,
				-std::cos(eccentricAnomaly) * d.SemiMajorAxis,
				0.0
			);
			return -d.SemiMinorAxisBasis * r.x - d.SemiMajorAxisBasis * r.y;
		}
		else if (d.Eccentricity > 1.0)
		{
			dx3d::Vec3d r(
				std::sinh(eccentricAnomaly) * d.SemiMinorAxis,
				std::cosh(eccentricAnomaly) * d.SemiMajorAxis,
				0.0
			);
			return -d.SemiMinorAxisBasis * r.x - d.SemiMajorAxisBasis * r.y;
		}
		else
		{
			double cosE = std::cos(eccentricAnomaly);
			dx3d::Vec3d r(
				d.PeriapsisDistance * std::sin(eccentricAnomaly) / (1.0 + cosE),
				d.PeriapsisDistance * cosE / (1.0 + cosE),
				0.0
			);
			return -d.SemiMinorAxisBasis * r.x + d.SemiMajorAxisBasis * r.y;
		}
	}

	inline dx3d::Vec3d GetFocalPositionAtEccentricAnomaly(const OrbitData& d, double eccentricAnomaly)
	{
		return GetCentralPositionAtEccentricAnomaly(d, eccentricAnomaly) + d.CenterPoint;
	}

	inline dx3d::Vec3d GetVelocityAtTrueAnomaly(const OrbitData& d, double trueAnomaly)
	{
		if (d.FocalParameter <= 0.0) return dx3d::Vec3d();

		double sqrtMGp = std::sqrt(d.AttractorMass * d.GravConst / d.FocalParameter);
		double vX = sqrtMGp * (d.Eccentricity + std::cos(trueAnomaly));
		double vY = sqrtMGp * std::sin(trueAnomaly);

		return -d.SemiMinorAxisBasis * vX - d.SemiMajorAxisBasis * vY;
	}

	inline void SetPositionAndVelocityByAnomaly(OrbitData& d)
	{
		d.positionRelativeToAttractor = GetFocalPositionAtEccentricAnomaly(d, d.EccentricAnomaly);
		d.velocityRelativeToAttractor = GetVelocityAtTrueAnomaly(d, d.TrueAnomaly);
	}

	inline void UpdateOrbitAnomaliesByTime(OrbitData& d, double deltaTime)
	{
		if (d.Eccentricity < 1.0)
		{
			d.MeanAnomaly += d.MeanMotion * deltaTime;
			d.MeanAnomaly = std::fmod(d.MeanAnomaly, PI_2);
			if (d.MeanAnomaly < 0.0) d.MeanAnomaly += PI_2;

			d.EccentricAnomaly = SolveKeplersEquationElliptical(d.MeanAnomaly, d.Eccentricity);

			// Near periapsis a single frame can change E by only nanoradians.
			// cos(E) rounds to 1 there; the sine still carries the signed phase.
			const double e = d.Eccentricity;
			d.TrueAnomaly = std::atan2(std::sqrt((1 - e) * (1 + e)) * std::sin(d.EccentricAnomaly),
				std::cos(d.EccentricAnomaly) - e);
			if (d.TrueAnomaly < 0) d.TrueAnomaly += PI_2;
		}
		else if (d.Eccentricity > 1.0)
		{
			d.MeanAnomaly += d.MeanMotion * deltaTime;
			d.EccentricAnomaly = SolveKeplersEquationHyperbolic(d.MeanAnomaly, d.Eccentricity);

			d.TrueAnomaly = std::atan2(
				std::sqrt(d.Eccentricity * d.Eccentricity - 1.0) * std::sinh(d.EccentricAnomaly),
				d.Eccentricity - std::cosh(d.EccentricAnomaly)
			);
		}

		SetPositionAndVelocityByAnomaly(d);
	}

	// Angle between two vectors in radians
	inline double AngleRad(const dx3d::Vec3d& from, const dx3d::Vec3d& to)
	{
		// Preserve small angles on reload and attractor changes as well.
		return std::atan2(dx3d::Vec3d::Cross(from, to).magnitude(), dx3d::Vec3d::Dot(from, to));
	}

	// Convert True Anomaly to Eccentric Anomaly
	inline double ConvertTrueToEccentricAnomaly(double trueAnomaly, double eccentricity)
	{
		if (eccentricity < 1.0)
		{
			// Elliptical
			double eCos = eccentricity * std::cos(trueAnomaly);
			double sinE = (std::sqrt(1.0 - eccentricity * eccentricity) * std::sin(trueAnomaly)) / (1.0 + eCos);
			double cosE = (eccentricity + std::cos(trueAnomaly)) / (1.0 + eCos);
			return std::atan2(sinE, cosE);
		}
		else if (eccentricity > 1.0)
		{
			// Hyperbolic
			double coshH = (eccentricity + std::cos(trueAnomaly)) / (1.0 + eccentricity * std::cos(trueAnomaly));
			// acosh returns positive; sign matches true anomaly
			double H = std::acosh(std::max(1.0, coshH));
			return (trueAnomaly < 0 || trueAnomaly > std::numbers::pi) ? -H : H;
		}
		else
		{
			// Parabolic
			return std::tan(trueAnomaly * 0.5);
		}
	}

}
