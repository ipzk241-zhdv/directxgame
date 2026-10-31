#pragma once
#include <Game/Kepler/OrbitData.h>
#include <Game/Kepler/UniversalKepler.h>
#include <cmath>
#include <numbers>
#include <vector>
#include <algorithm>

namespace Simulator::Kepler
{
	constexpr double PI_2 = 6.28318530717958647692;

	inline double SolveKeplersEquationElliptical(double M, double e)
	{
		double E = M; // Initial guess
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

			double cosE = std::cos(d.EccentricAnomaly);
			d.TrueAnomaly = std::acos(std::clamp((cosE - d.Eccentricity) / (1.0 - d.Eccentricity * cosE), -1.0, 1.0));
			if (d.MeanAnomaly > std::numbers::pi) d.TrueAnomaly = PI_2 - d.TrueAnomaly;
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

	inline void ComputeSphereOfInfluence(OrbitData& d)
	{
		d.SphereOfInfluenceRadius = 0.0;
		if (!d.ParentEntity.isNull() && d.AttractorMass > 0.0 && d.BodyMass > 0.0
			&& d.Eccentricity >= 0.0 && d.Eccentricity < 1.0
			&& d.SemiMajorAxis > 0.0 && std::isfinite(d.SemiMajorAxis)
			&& std::isfinite(d.BodyMass) && std::isfinite(d.AttractorMass))
		{
			d.SphereOfInfluenceRadius = d.SemiMajorAxis * std::pow(d.BodyMass / d.AttractorMass, 2.0 / 5.0);
		}
		else
		{
			// Root/free-flight bodies have no local patched-conic SOI.
			d.SphereOfInfluenceRadius = 0.0;
		}
	}

	inline void CalculateOrbitStateFromElements(OrbitData& d)
	{
		d.MG = d.AttractorMass * d.GravConst;
		d.OrbitNormal = -dx3d::Vec3d::Cross(d.SemiMajorAxisBasis, d.SemiMinorAxisBasis).normalized();

		// Assuming Ecliptic Normal is standard Up (0, 1, 0)
		dx3d::Vec3d eclipticNormal(0.0, 1.0, 0.0);
		d.OrbitNormalDotEclipticNormal = dx3d::Vec3d::Dot(d.OrbitNormal, eclipticNormal);

		if (d.Eccentricity < 1.0)
		{
			d.OrbitCompressionRatio = 1.0 - d.Eccentricity * d.Eccentricity;
			d.CenterPoint = -d.SemiMajorAxisBasis * d.SemiMajorAxis * d.Eccentricity;
			d.Period = PI_2 * std::sqrt(std::pow(d.SemiMajorAxis, 3) / d.MG);
			d.MeanMotion = PI_2 / d.Period;
			d.Apoapsis = d.CenterPoint - d.SemiMajorAxisBasis * d.SemiMajorAxis;
			d.Periapsis = d.CenterPoint + d.SemiMajorAxisBasis * d.SemiMajorAxis;
			d.PeriapsisDistance = d.Periapsis.magnitude();
			d.ApoapsisDistance = d.Apoapsis.magnitude();
		}
		else if (d.Eccentricity > 1.0)
		{
			double inf = std::numeric_limits<double>::infinity();
			d.CenterPoint = d.SemiMajorAxisBasis * d.SemiMajorAxis * d.Eccentricity;
			d.Period = inf;
			d.MeanMotion = std::sqrt(d.MG / std::pow(d.SemiMajorAxis, 3));
			d.Apoapsis = dx3d::Vec3d(inf, inf, inf);
			d.Periapsis = d.CenterPoint - d.SemiMajorAxisBasis * d.SemiMajorAxis;
			d.PeriapsisDistance = d.Periapsis.magnitude();
			d.ApoapsisDistance = inf;
		}
		else
		{
			double inf = std::numeric_limits<double>::infinity();
			d.CenterPoint = dx3d::Vec3d();
			d.Period = inf;
			d.MeanMotion = std::sqrt(d.MG * 0.5 / std::pow(d.PeriapsisDistance, 3));
			d.Apoapsis = dx3d::Vec3d(inf, inf, inf);
			d.PeriapsisDistance = d.SemiMajorAxis;
			d.SemiMajorAxis = 0.0;
			d.Periapsis = -d.SemiMajorAxisBasis * d.PeriapsisDistance;
			d.ApoapsisDistance = inf;
		}

		d.positionRelativeToAttractor = GetFocalPositionAtEccentricAnomaly(d, d.EccentricAnomaly);

		double comp = d.Eccentricity < 1.0
			? (1.0 - d.Eccentricity * d.Eccentricity)
			: (d.Eccentricity * d.Eccentricity - 1.0);
		d.FocalParameter = d.SemiMajorAxis * comp;

		d.velocityRelativeToAttractor = GetVelocityAtTrueAnomaly(d, d.TrueAnomaly);
		d.AttractorDistance = d.positionRelativeToAttractor.magnitude();
		ComputeSphereOfInfluence(d);

		d.visualDirty = true;
	}

	// Helper: Angle between two vectors in radians
	inline double AngleRad(const dx3d::Vec3d& from, const dx3d::Vec3d& to)
	{
		double dot = dx3d::Vec3d::Dot(from.normalized(), to.normalized());
		return std::acos(std::clamp(dot, -1.0, 1.0));
	}

	// Helper: Convert True Anomaly to Eccentric Anomaly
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

	inline void CalculateOrbitStateFromOrbitalVectors(OrbitData& d)
	{
		d.MG = d.AttractorMass * d.GravConst;
		d.AttractorDistance = d.positionRelativeToAttractor.magnitude();

		dx3d::Vec3d h = dx3d::Vec3d::Cross(d.positionRelativeToAttractor, d.velocityRelativeToAttractor);
		const auto eccentricityVector = dx3d::Vec3d::Cross(d.velocityRelativeToAttractor, h) / d.MG
			- d.positionRelativeToAttractor / d.AttractorDistance;
		const bool radialState = h.sqrMagnitude() <= 1e-12 * d.AttractorDistance * d.AttractorDistance
			* d.velocityRelativeToAttractor.sqrMagnitude();
		d.radialTrajectory = radialState;
		d.vectorPropagation = radialState || std::abs(eccentricityVector.magnitude() - 1.0) < 1e-7;
		if (d.vectorPropagation) {
			d.Eccentricity = eccentricityVector.magnitude();
			d.FocalParameter = h.sqrMagnitude() / d.MG;
			d.OrbitNormal = h.normalized();
			d.SemiMajorAxisBasis = eccentricityVector.normalized();
			d.SemiMinorAxisBasis = -dx3d::Vec3d::Cross(d.OrbitNormal, d.SemiMajorAxisBasis);
			d.PeriapsisDistance = d.FocalParameter / (1 + d.Eccentricity);
			d.Periapsis = d.SemiMajorAxisBasis * d.PeriapsisDistance;
			d.SemiMajorAxis = d.SemiMinorAxis = d.MeanMotion = 0;
			d.Period = d.ApoapsisDistance = std::numeric_limits<double>::infinity();
			d.SphereOfInfluenceRadius = 0;
			d.visualDirty = true;
			return;
		}
		d.OrbitNormal = h.normalized();

		dx3d::Vec3d ecc;
		dx3d::Vec3d eclipticUp(0.0, 1.0, 0.0); // Assuming EclipticConstants.EclipticUp is Y-up

		// If the object is falling straight down (or perfectly straight up), cross product is 0
		if (d.OrbitNormal.sqrMagnitude() < 0.99)
		{
			d.OrbitNormal = dx3d::Vec3d::Cross(d.positionRelativeToAttractor, eclipticUp).normalized();
			ecc = dx3d::Vec3d();
		}
		else
		{
			ecc = dx3d::Vec3d::Cross(d.velocityRelativeToAttractor, h) / d.MG -
				(d.positionRelativeToAttractor / d.AttractorDistance);
		}

		d.OrbitNormalDotEclipticNormal = dx3d::Vec3d::Dot(d.OrbitNormal, eclipticUp);
		d.FocalParameter = h.sqrMagnitude() / d.MG;
		d.Eccentricity = ecc.magnitude();

		d.SemiMinorAxisBasis = dx3d::Vec3d::Cross(h, -ecc).normalized();
		if (d.SemiMinorAxisBasis.sqrMagnitude() < 0.99)
		{
			d.SemiMinorAxisBasis = dx3d::Vec3d::Cross(d.OrbitNormal, d.positionRelativeToAttractor).normalized();
		}

		d.SemiMajorAxisBasis = dx3d::Vec3d::Cross(d.OrbitNormal, d.SemiMinorAxisBasis).normalized();

		double inf = std::numeric_limits<double>::infinity();

		// Branching based on orbit shape
		if (d.Eccentricity < 1.0) // Elliptical
		{
			d.OrbitCompressionRatio = 1.0 - d.Eccentricity * d.Eccentricity;
			d.SemiMajorAxis = d.FocalParameter / d.OrbitCompressionRatio;
			d.SemiMinorAxis = d.SemiMajorAxis * std::sqrt(d.OrbitCompressionRatio);
			d.CenterPoint = -ecc * d.SemiMajorAxis;

			double p = std::sqrt(std::pow(d.SemiMajorAxis, 3) / d.MG);
			d.Period = PI_2 * p;
			d.MeanMotion = 1.0 / p;

			d.Apoapsis = d.CenterPoint - d.SemiMajorAxisBasis * d.SemiMajorAxis;
			d.Periapsis = d.CenterPoint + d.SemiMajorAxisBasis * d.SemiMajorAxis;
			d.PeriapsisDistance = d.Periapsis.magnitude();
			d.ApoapsisDistance = d.Apoapsis.magnitude();

			d.TrueAnomaly = AngleRad(d.positionRelativeToAttractor, d.SemiMajorAxisBasis);
			if (dx3d::Vec3d::Dot(dx3d::Vec3d::Cross(d.positionRelativeToAttractor, -d.SemiMajorAxisBasis), d.OrbitNormal) < 0.0)
			{
				d.TrueAnomaly = PI_2 - d.TrueAnomaly;
			}

			d.EccentricAnomaly = ConvertTrueToEccentricAnomaly(d.TrueAnomaly, d.Eccentricity);
			d.MeanAnomaly = d.EccentricAnomaly - d.Eccentricity * std::sin(d.EccentricAnomaly);
		}
		else if (d.Eccentricity > 1.0) // Hyperbolic
		{
			d.OrbitCompressionRatio = d.Eccentricity * d.Eccentricity - 1.0;
			d.SemiMajorAxis = d.FocalParameter / d.OrbitCompressionRatio;
			d.SemiMinorAxis = d.SemiMajorAxis * std::sqrt(d.OrbitCompressionRatio);
			d.CenterPoint = ecc * d.SemiMajorAxis;

			d.Period = inf;
			d.MeanMotion = std::sqrt(d.MG / std::pow(d.SemiMajorAxis, 3));

			d.Apoapsis = dx3d::Vec3d(inf, inf, inf);
			d.Periapsis = d.CenterPoint - d.SemiMajorAxisBasis * d.SemiMajorAxis;
			d.PeriapsisDistance = d.Periapsis.magnitude();
			d.ApoapsisDistance = inf;

			d.TrueAnomaly = AngleRad(d.positionRelativeToAttractor, ecc);
			if (dx3d::Vec3d::Dot(dx3d::Vec3d::Cross(d.positionRelativeToAttractor, -d.SemiMajorAxisBasis), d.OrbitNormal) < 0.0)
			{
				d.TrueAnomaly = -d.TrueAnomaly;
			}

			d.EccentricAnomaly = ConvertTrueToEccentricAnomaly(d.TrueAnomaly, d.Eccentricity);
			d.MeanAnomaly = std::sinh(d.EccentricAnomaly) * d.Eccentricity - d.EccentricAnomaly;
		}
		else // Parabolic
		{
			d.OrbitCompressionRatio = 0.0;
			d.SemiMajorAxis = 0.0;
			d.SemiMinorAxis = 0.0;
			d.PeriapsisDistance = h.sqrMagnitude() / d.MG;
			d.CenterPoint = dx3d::Vec3d();
			d.Periapsis = -d.SemiMinorAxisBasis * d.PeriapsisDistance;

			d.Period = inf;
			d.MeanMotion = std::sqrt(d.MG / std::pow(d.PeriapsisDistance, 3));

			d.Apoapsis = dx3d::Vec3d(inf, inf, inf);
			d.ApoapsisDistance = inf;

			d.TrueAnomaly = AngleRad(d.positionRelativeToAttractor, ecc);
			if (dx3d::Vec3d::Dot(dx3d::Vec3d::Cross(d.positionRelativeToAttractor, -d.SemiMajorAxisBasis), d.OrbitNormal) < 0.0)
			{
				d.TrueAnomaly = -d.TrueAnomaly;
			}

			d.EccentricAnomaly = ConvertTrueToEccentricAnomaly(d.TrueAnomaly, d.Eccentricity);
			d.MeanAnomaly = std::sinh(d.EccentricAnomaly) * d.Eccentricity - d.EccentricAnomaly;
		}

		ComputeSphereOfInfluence(d);
		
		d.visualDirty = true;
	}

	inline dx3d::Vec3d GetCentralPositionAtTrueAnomaly(const OrbitData& d, double trueAnomaly)
    {
        double ecc = ConvertTrueToEccentricAnomaly(trueAnomaly, d.Eccentricity);
        return GetCentralPositionAtEccentricAnomaly(d, ecc);
    }

    inline dx3d::Vec3d GetFocalPositionAtTrueAnomaly(const OrbitData& d, double trueAnomaly)
    {
        return GetCentralPositionAtTrueAnomaly(d, trueAnomaly) + d.CenterPoint;
    }

    inline double CalcTrueAnomalyForDistance(const OrbitData& d, double distance)
    {
        if (d.Eccentricity <= 0.0) return std::numbers::pi;
        
        // Derived from the polar orbital equation: r = p / (1 + e * cos(nu))
        double cosNu = (d.FocalParameter / distance - 1.0) / d.Eccentricity;
        return std::acos(std::clamp(cosNu, -1.0, 1.0));
    }

    inline void GenerateEllipticOrbitPoints(const OrbitData& d, std::vector<dx3d::Vec3d>& orbitPoints, int orbitPointsCount, const dx3d::Vec3d& origin)
    {
        orbitPoints.resize(orbitPointsCount);

        for (int i = 0; i < orbitPointsCount; ++i)
        {
            double eccentricAnomaly = i * PI_2 / (orbitPointsCount - 1);
            orbitPoints[i] = GetFocalPositionAtEccentricAnomaly(d, eccentricAnomaly) + origin;
        }
    }

    inline void GenerateHyperbolicOrbitPoints(const OrbitData& d, std::vector<dx3d::Vec3d>& orbitPoints, int orbitPointsCount, const dx3d::Vec3d& origin, double maxDistance)
    {
        if (maxDistance < d.PeriapsisDistance)
        {
            orbitPoints.clear();
            return;
        }

        double maxAngle = CalcTrueAnomalyForDistance(d, maxDistance);
        orbitPoints.resize(orbitPointsCount);

        for (int i = 0; i < orbitPointsCount; ++i)
        {
            double trueAnomaly = -maxAngle + i * (2.0 * maxAngle) / (orbitPointsCount - 1);
            orbitPoints[i] = GetFocalPositionAtTrueAnomaly(d, trueAnomaly) + origin;
        }
    }

    inline void GetOrbitPoints(const OrbitData& d, std::vector<dx3d::Vec3d>& orbitPoints, int orbitPointsCount, const dx3d::Vec3d& gravitySourceOrigin, double maxDistance = 500.0)
    {
        if (d.vectorPropagation) {
            orbitPoints.clear();
            // A radial path has no conic plane; do not draw a fabricated ellipse.
            if (orbitPointsCount < 2 || d.radialTrajectory || d.FocalParameter <= 0 || maxDistance <= d.PeriapsisDistance) return;
            const double limit = CalcTrueAnomalyForDistance(d, maxDistance);
            for (int i = 0; i < orbitPointsCount; ++i) {
                const double angle = -limit + 2*limit*i/(orbitPointsCount-1);
                const double radius = d.FocalParameter/(1+d.Eccentricity*std::cos(angle));
                orbitPoints.push_back(gravitySourceOrigin +
                    (d.SemiMajorAxisBasis*std::cos(angle)-d.SemiMinorAxisBasis*std::sin(angle))*radius);
            }
            return;
        }
        if (orbitPointsCount < 2)
        {
            orbitPoints.clear();
            return;
        }

        if (d.Eccentricity < 1.0)
        {
            GenerateEllipticOrbitPoints(d, orbitPoints, orbitPointsCount, gravitySourceOrigin);
        }
        else
        {
            GenerateHyperbolicOrbitPoints(d, orbitPoints, orbitPointsCount, gravitySourceOrigin, maxDistance);
        }
    }

	inline void UpdateAllOrbits(std::vector<OrbitData>& allOrbits, double scaledDeltaTime)
	{
		for (size_t i = 0; i < allOrbits.size(); ++i)
		{
			// Only update orbits that have a valid attractor
			if (allOrbits[i].AttractorMass > 0.0)
			{
				UpdateOrbitAnomaliesByTime(allOrbits[i], scaledDeltaTime);
			}
		}
	}
}
