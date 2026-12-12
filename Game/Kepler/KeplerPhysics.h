#pragma once
#include <Game/Kepler/KeplerAnomalies.h>
#include <Game/Kepler/UniversalKepler.h>
#include <vector>

namespace Simulator::Kepler
{
	// Only bound bodies with a parent have a finite Laplace sphere.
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

	namespace detail {
		inline void setVectorOrbit(OrbitData& orbit, const dx3d::Vec3d& eccentricityVector) {
			// A radial or near-parabolic state has no usable finite period.
			orbit.SemiMajorAxisBasis = eccentricityVector.normalized();
			orbit.SemiMinorAxisBasis = -dx3d::Vec3d::Cross(orbit.OrbitNormal, orbit.SemiMajorAxisBasis);
			orbit.PeriapsisDistance = orbit.FocalParameter / (1 + orbit.Eccentricity);
			orbit.Periapsis = orbit.SemiMajorAxisBasis * orbit.PeriapsisDistance;
			orbit.SemiMajorAxis = orbit.SemiMinorAxis = orbit.MeanMotion = 0;
			orbit.Period = orbit.ApoapsisDistance = std::numeric_limits<double>::infinity();
			orbit.SphereOfInfluenceRadius = 0;
		}

		inline void setConicShape(OrbitData& orbit, const dx3d::Vec3d& eccentricityVector) {
			const double e = orbit.Eccentricity;
			const bool bound = e < 1;
			orbit.OrbitCompressionRatio = bound ? 1 - e * e : e * e - 1;
			orbit.SemiMajorAxis = orbit.FocalParameter / orbit.OrbitCompressionRatio;
			orbit.SemiMinorAxis = orbit.SemiMajorAxis * std::sqrt(orbit.OrbitCompressionRatio);

			const auto major = orbit.SemiMajorAxisBasis * orbit.SemiMajorAxis;
			const double axisCubed = std::pow(orbit.SemiMajorAxis, 3);
			if (bound) {
				orbit.CenterPoint = -eccentricityVector * orbit.SemiMajorAxis;
				const double timeScale = std::sqrt(axisCubed / orbit.MG);
				orbit.Period = PI_2 * timeScale;
				orbit.MeanMotion = 1.0 / timeScale;
				orbit.Apoapsis = orbit.CenterPoint - major;
				orbit.ApoapsisDistance = orbit.Apoapsis.magnitude();
				orbit.Periapsis = orbit.CenterPoint + major;
			} else {
				constexpr double infinity = std::numeric_limits<double>::infinity();
				orbit.CenterPoint = eccentricityVector * orbit.SemiMajorAxis;
				orbit.Period = infinity;
				orbit.MeanMotion = std::sqrt(orbit.MG / axisCubed);
				orbit.Apoapsis = {infinity, infinity, infinity};
				orbit.ApoapsisDistance = infinity;
				orbit.Periapsis = orbit.CenterPoint - major;
			}
			orbit.PeriapsisDistance = orbit.Periapsis.magnitude();
		}

		inline void setConicPhase(OrbitData& orbit, const dx3d::Vec3d& eccentricityVector) {
			const bool bound = orbit.Eccentricity < 1;
			const auto& position = orbit.positionRelativeToAttractor;
			orbit.TrueAnomaly = AngleRad(position, bound ? orbit.SemiMajorAxisBasis : eccentricityVector);
			const auto side = dx3d::Vec3d::Cross(position, -orbit.SemiMajorAxisBasis);
			// Elliptical anomalies wrap; hyperbolic anomalies keep their sign.
			if (dx3d::Vec3d::Dot(side, orbit.OrbitNormal) < 0.0)
				orbit.TrueAnomaly = bound ? PI_2 - orbit.TrueAnomaly : -orbit.TrueAnomaly;

			const double anomaly = ConvertTrueToEccentricAnomaly(orbit.TrueAnomaly, orbit.Eccentricity);
			orbit.EccentricAnomaly = anomaly;
			orbit.MeanAnomaly = bound
				? anomaly - orbit.Eccentricity * std::sin(anomaly)
				: std::sinh(anomaly) * orbit.Eccentricity - anomaly;
		}
	}

	inline void CalculateOrbitStateFromOrbitalVectors(OrbitData& orbit)
	{
		using dx3d::Vec3d;
		const auto& position = orbit.positionRelativeToAttractor;
		const auto& velocity = orbit.velocityRelativeToAttractor;
		orbit.MG = orbit.AttractorMass * orbit.GravConst;
		orbit.AttractorDistance = position.magnitude();
		const auto momentum = Vec3d::Cross(position, velocity);
		auto eccentricity = Vec3d::Cross(velocity, momentum) / orbit.MG - position / orbit.AttractorDistance;

		orbit.OrbitNormal = momentum.normalized();
		orbit.FocalParameter = momentum.sqrMagnitude() / orbit.MG;
		orbit.Eccentricity = eccentricity.magnitude();
		orbit.visualDirty = true;
		const double radialThreshold = 1e-12 * orbit.AttractorDistance * orbit.AttractorDistance * velocity.sqrMagnitude();
		orbit.radialTrajectory = momentum.sqrMagnitude() <= radialThreshold;
		orbit.vectorPropagation = orbit.radialTrajectory || std::abs(orbit.Eccentricity - 1.0) < 1e-7;
		if (orbit.vectorPropagation) {
			detail::setVectorOrbit(orbit, eccentricity);
			return;
		}

		const Vec3d eclipticUp{0, 1, 0};
		if (orbit.OrbitNormal.sqrMagnitude() < 0.99) {
			orbit.OrbitNormal = Vec3d::Cross(position, eclipticUp).normalized();
			eccentricity = {};
			orbit.Eccentricity = 0;
		}
		orbit.OrbitNormalDotEclipticNormal = Vec3d::Dot(orbit.OrbitNormal, eclipticUp);
		orbit.SemiMinorAxisBasis = Vec3d::Cross(momentum, -eccentricity).normalized();
		// A circular orbit has no unique periapsis. Use the current radius instead.
		if (orbit.SemiMinorAxisBasis.sqrMagnitude() < 0.99)
			orbit.SemiMinorAxisBasis = Vec3d::Cross(orbit.OrbitNormal, position).normalized();
		orbit.SemiMajorAxisBasis = Vec3d::Cross(orbit.OrbitNormal, orbit.SemiMinorAxisBasis).normalized();

		detail::setConicShape(orbit, eccentricity);
		detail::setConicPhase(orbit, eccentricity);
		ComputeSphereOfInfluence(orbit);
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

	inline void GetOrbitPoints(const OrbitData& d, std::vector<dx3d::Vec3d>& orbitPoints,
		int orbitPointsCount, const dx3d::Vec3d& gravitySourceOrigin, double maxDistance = 500.0)
	{
		orbitPoints.clear();
		if (orbitPointsCount < 2) return;

		if (d.vectorPropagation) {
			// A radial path has no conic plane; do not draw a fabricated ellipse.
			if (d.radialTrajectory || d.FocalParameter <= 0 || maxDistance <= d.PeriapsisDistance) return;
			const double limit = CalcTrueAnomalyForDistance(d, maxDistance);
			orbitPoints.reserve(orbitPointsCount);
			for (int i = 0; i < orbitPointsCount; ++i) {
				const double angle = -limit + 2 * limit * i / (orbitPointsCount - 1);
				const double radius = d.FocalParameter / (1 + d.Eccentricity * std::cos(angle));
				const auto direction = d.SemiMajorAxisBasis * std::cos(angle) - d.SemiMinorAxisBasis * std::sin(angle);
				orbitPoints.push_back(gravitySourceOrigin + direction * radius);
			}
		} else if (d.Eccentricity < 1.0) {
			GenerateEllipticOrbitPoints(d, orbitPoints, orbitPointsCount, gravitySourceOrigin);
		} else {
			GenerateHyperbolicOrbitPoints(d, orbitPoints, orbitPointsCount, gravitySourceOrigin, maxDistance);
		}
	}

	inline void UpdateAllOrbits(std::vector<OrbitData>& allOrbits, double scaledDeltaTime)
	{
		for (auto& orbit : allOrbits) {
			if (orbit.AttractorMass > 0.0) UpdateOrbitAnomaliesByTime(orbit, scaledDeltaTime);
		}
	}
}
