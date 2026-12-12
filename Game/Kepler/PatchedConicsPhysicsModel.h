#pragma once
#include <Game/Kepler/PhysicsModel.h>
#include <Game/Kepler/OrbitSystem.h>
#include <DX3D/Game/CoreComponents.h>
#include <DX3D/Game/ComponentStorage.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Simulator {
	// ECS-facing kernel shared by live simulation and isolated sessions.
	class PatchedConicsPhysicsModel final {
		using Entity = dx3d::Entity;
		using State = dx3d::OrbitSystem::WorldState;

		// Only valid for one advance() call. The world may be live or a snapshot;
		// the kernel never keeps references to either between calls.
		struct StepContext {
			dx3d::OrbitSystem& orbits;
			const dx3d::TransformSystem& transforms;
			const dx3d::ComponentStorage<dx3d::CelestialBodyComponent>& bodies;
			std::vector<Entity> travellers;
			Entity root;
		};

		struct Source {
			Entity entity;
			double radius, speed;
			int depth;
			State state;
		};

		enum class SwitchPoint { IntervalStart, Boundary };
		static constexpr double boundaryDeadband = 1e-7;
		static constexpr int bisectionIterations = 40;

	public:
		struct Transition { Entity entity, from, to; double epoch; };
		std::vector<Transition> recentTransitions;
		size_t maxSteps = 128;

		PhysicsStepResult advance(dx3d::OrbitSystem& orbits,
			const dx3d::TransformSystem& transforms,
			const dx3d::ComponentStorage<dx3d::CelestialBodyComponent>& bodies,
			double duration, double epoch) {
			PhysicsStepResult result;
			if (!std::isfinite(duration) || duration < 0.0) {
				result.error = "Simulation requires a finite forward time interval.";
				return result;
			}

			// Refresh dirty elements and world positions even when paused.
			orbits.UpdateAll(0.0, &transforms);
			StepContext context{ orbits, transforms, bodies, {}, Entity::Null };
			orbits.forEach([&](Entity entity, const OrbitData& orbit) {
				if (orbit.attractorPolicy == AttractorPolicy::Automatic && !orbit.isFrozen)
					context.travellers.push_back(entity);
			});
			if (duration == 0.0) return result;
			if (!validateAutomaticScene(context, result)) return result;

			for (size_t step = 0; step < maxSteps && result.advanced < duration; ++step) {
				if (!advanceInterval(context, duration, epoch, result)) return result;
			}
			result.limited = result.advanced < duration;
			return result;
		}

	private:
		static bool validateAutomaticScene(StepContext& context, PhysicsStepResult& result) {
			if (context.travellers.empty()) return true; // Manual-only scenes need no root.

			for (Entity entity : context.bodies.getRawEntities()) {
				const auto& body = context.bodies.get(entity);
				if (!body.systemRoot) continue;
				if (!context.root.isNull() || !body.providesGravity || !(body.mass > 0.0) || !std::isfinite(body.mass)
					|| (context.orbits.hasOrbit(entity) && !context.orbits.getOrbit(entity).ParentEntity.isNull())) {
					result.error = "Choose exactly one parentless, positive-mass gravity source as system root.";
					return false;
				}
				context.root = entity;
			}
			if (context.root.isNull()) {
				result.error = "Automatic switching needs a designated system root (select the Sun in the Inspector).";
				return false;
			}
			for (Entity traveller : context.travellers) {
				if (context.bodies.has(traveller) && context.bodies.get(traveller).providesGravity) {
					result.error = "Automatic travellers must have Eligible gravity source disabled.";
					return false;
				}
			}
			return true;
		}

		bool advanceInterval(const StepContext& context, double duration, double epoch, PhysicsStepResult& result) {
			const auto sources = collectSources(context);
			if (!context.travellers.empty() && std::none_of(sources.begin(), sources.end(),
				[&](const Source& source) { return source.entity == context.root; })) {
				result.error = "System root has no valid world state.";
				return false;
			}

			// A newly placed or edited traveller can already be inside another SOI.
			const double startEpoch = epoch + result.advanced;
			if (!reconcileAttractors(context, sources, startEpoch, SwitchPoint::IntervalStart, result)) return false;

			double dt = boundedInterval(context, sources, duration - result.advanced);
			if (!std::isfinite(dt) || dt <= 0 || result.advanced + dt == result.advanced) {
				result.error = "SOI stepping reached numerical precision limits.";
				return false;
			}

			const auto before = context.orbits.getRawData();
			sampleAt(context, before, dt);
			if (propagationFailed(before, context.orbits.getRawData())) {
				sampleAt(context, before, 0.0);
				result.error = "Orbit propagation failed; last valid state retained.";
				return false;
			}

			if (attractorChanged(context)) {
				dt = locateBoundary(context, before, dt);
				sampleAt(context, before, dt);
				// The coast to the boundary succeeded, even if the frame conversion
				// fails. Unlike a propagation failure, this consumes simulation time.
				const auto atEvent = collectSources(context);
				if (!reconcileAttractors(context, atEvent, startEpoch + dt, SwitchPoint::Boundary, result)) {
					result.advanced += dt;
					return false;
				}
			}
			result.advanced += dt;
			return true;
		}

		static double radialSpeedBound(const OrbitData& orbit) {
			return std::sqrt(orbit.velocityRelativeToAttractor.sqrMagnitude() + 2 * orbit.MG / orbit.AttractorDistance);
		}

		static double boundedInterval(const StepContext& context, const std::vector<Source>& sources, double dt) {
			// Radial motion has no finite global periapsis-speed bound. Limit
			// the interval locally, including in scenes without SOI switching.
			for (const auto& orbit : context.orbits.getRawData()) {
				if (orbit.isFrozen || orbit.ParentEntity.isNull() || !orbit.radialTrajectory) continue;
				dt = std::min(dt, 0.49 * orbit.AttractorDistance / radialSpeedBound(orbit));
			}

			for (Entity traveller : context.travellers) {
				State state;
				context.orbits.getWorldState(traveller, state, context.transforms);
				const double speed = speedBound(context.orbits, traveller);
				for (const auto& source : sources) {
					if (source.entity == context.root || !context.orbits.canUseAttractor(traveller, source.entity)) continue;
					const double distance = (state.position - source.state.position).magnitude();
					const double relativeSpeed = speed + source.speed;
					if (!(relativeSpeed > 0.0)) continue;

					// Avoid skipping an entire moving sphere between samples. A
					// minimum step near the surface lets us actually cross it.
					const double tolerance = std::max(1e-8, source.radius * boundaryDeadband);
					const double clearance = std::abs(distance - source.radius);
					dt = std::min(dt, std::max(clearance * 0.8, tolerance * 4) / relativeSpeed);
				}
			}
			return dt;
		}

		// Every bisection trial starts from the same orbital state. Its time
		// is measured from the interval start, not from the preceding trial.
		static void sampleAt(const StepContext& context, const std::vector<OrbitData>& before, double dt) {
			context.orbits.getRawData() = before;
			context.orbits.UpdateAll(dt, &context.transforms);
		}

		static bool propagationFailed(const std::vector<OrbitData>& before, const std::vector<OrbitData>& after) {
			// OrbitSystem freezes a body on numerical failure. Bodies that
			// were already frozen by the user are not errors.
			for (size_t i = 0; i < before.size(); ++i) {
				if (!before[i].isFrozen && after[i].isFrozen) return true;
			}
			return false;
		}

		static bool attractorChanged(const StepContext& context) {
			if (context.travellers.empty()) return false;
			const auto sources = collectSources(context);
			for (Entity traveller : context.travellers) {
				State state;
				if (!context.orbits.getWorldState(traveller, state, context.transforms)) return true;
				const Entity desired = selectAttractor(context, traveller, state.position, sources);
				if (desired != context.orbits.getOrbit(traveller).ParentEntity) return true;
			}
			return false;
		}

		static double locateBoundary(const StepContext& context, const std::vector<OrbitData>& before, double high) {
			double low = 0.0;
			for (int iteration = 0; iteration < bisectionIterations; ++iteration) {
				const double mid = low + (high - low) * 0.5;
				sampleAt(context, before, mid);
				if (attractorChanged(context)) high = mid;
				else low = mid;
			}
			// Use the crossed side, including an event at the exact end of the step.
			return high;
		}

		bool reconcileAttractors(const StepContext& context, const std::vector<Source>& sources,
			double epoch, SwitchPoint point, PhysicsStepResult& result) {
			for (Entity traveller : context.travellers) {
				State state;
				const bool valid = context.orbits.getWorldState(traveller, state, context.transforms);
				if (!valid && point == SwitchPoint::IntervalStart) {
					result.error = "Invalid traveller hierarchy.";
					return false;
				}
				const Entity desired = selectAttractor(context, traveller, state.position, sources);
				if (desired == context.orbits.getOrbit(traveller).ParentEntity) continue;
				if (!switchTo(context, traveller, desired, epoch, result)) {
					result.error = point == SwitchPoint::IntervalStart
						? "SOI conversion rejected an unsupported or invalid orbit. Simulation paused."
						: "SOI conversion rejected an unsupported orbit at the boundary.";
					return false;
				}
			}
			return true;
		}

		// Sum the local speed bound in every parent frame, up to the root.
		static double speedBound(const dx3d::OrbitSystem& orbits, Entity e) {
			double speed = 0;
			for (size_t depth = 0; !e.isNull() && orbits.hasOrbit(e); ++depth) {
				if (depth > orbits.getRawData().size()) return std::numeric_limits<double>::infinity();
				const auto& orbit = orbits.getOrbit(e);
				if (!orbit.isFrozen) {
					if (orbit.ParentEntity.isNull()) speed += orbit.velocityRelativeToAttractor.magnitude();
					else if (orbit.radialTrajectory)
						speed += radialSpeedBound(orbit);
					else if (orbit.FocalParameter > 0.0)
						speed += std::sqrt(orbit.MG / orbit.FocalParameter) * (1.0 + orbit.Eccentricity);
					else return std::numeric_limits<double>::infinity();
				}
				e = orbit.ParentEntity;
			}
			return speed;
		}

		static std::vector<Source> collectSources(const StepContext& context) {
			std::vector<Source> sources;
			if (context.travellers.empty()) return sources;

			const auto& orbits = context.orbits;
			for (Entity entity : context.bodies.getRawEntities()) {
				const auto& body = context.bodies.get(entity);
				if (!body.providesGravity || !(body.mass > 0.0) || !std::isfinite(body.mass)) continue;
				State state;
				if (!orbits.getWorldState(entity, state, context.transforms)) continue;

				// The root is the fallback, not a finite sphere.
				if (entity == context.root) {
					sources.push_back({ entity, 0, speedBound(orbits, entity), 0, state });
					continue;
				}
				if (!orbits.hasOrbit(entity)) continue;
				const auto& orbit = orbits.getOrbit(entity);
				if (orbit.attractorPolicy != AttractorPolicy::Manual || !(orbit.SphereOfInfluenceRadius > 0)
					|| !std::isfinite(orbit.SphereOfInfluenceRadius)) continue;

				// Only consider local spheres that belong to this root's hierarchy.
				Entity ancestor = entity;
				int depth = 0;
				while (ancestor != context.root && orbits.hasOrbit(ancestor) && depth <= static_cast<int>(orbits.getRawData().size())) {
					ancestor = orbits.getOrbit(ancestor).ParentEntity;
					++depth;
				}
				if (ancestor == context.root) {
					sources.push_back({ entity, orbit.SphereOfInfluenceRadius, speedBound(orbits, entity), depth, state });
				}
			}
			return sources;
		}

		static Entity selectAttractor(const StepContext& context, Entity traveller, const dx3d::Vec3d& position,
			const std::vector<Source>& sources) {
			Entity best = context.root;
			int bestDepth = 0;
			double bestRatio = std::numeric_limits<double>::infinity();
			const Entity current = context.orbits.getOrbit(traveller).ParentEntity;
			for (const auto& source : sources) {
				if (source.entity == context.root || !context.orbits.canUseAttractor(traveller, source.entity)) continue;
				const double ratio = (position - source.state.position).magnitude() / source.radius;
				// Retain the current frame within a small band around its surface.
				const double threshold = source.entity == current ? 1.0 + boundaryDeadband : 1.0 - boundaryDeadband;
				if (ratio > threshold) continue;

				// Prefer the deepest sphere. For overlapping siblings, retain the
				// current one, then compare normalized distance and finally ID.
				if (source.depth < bestDepth) continue;
				if (source.depth == bestDepth && source.entity != current) {
					if (best == current) continue;
					const bool closer = ratio < bestRatio || (ratio == bestRatio && source.entity.id < best.id);
					if (!closer) continue;
				}
				best = source.entity;
				bestDepth = source.depth;
				bestRatio = ratio;
			}
			return best;
		}

		bool switchTo(const StepContext& context, Entity entity, Entity parent, double epoch, PhysicsStepResult& result) {
			const Entity previous = context.orbits.getOrbit(entity).ParentEntity;
			if (!context.bodies.has(parent)) return false;
			if (!context.orbits.changeAttractor(entity, parent, context.bodies.get(parent).mass, context.transforms)) return false;

			recentTransitions.push_back({ entity, previous, parent, epoch });
			State state, fromState, toState;
			context.orbits.getWorldState(entity, state, context.transforms);
			context.orbits.getWorldState(previous, fromState, context.transforms);
			context.orbits.getWorldState(parent, toState, context.transforms);
			result.events.push_back({ PhysicsEvent::Kind::AttractorChanged, entity, previous, parent,
				epoch, state.position, fromState.position, toState.position });
			if (recentTransitions.size() > 32) recentTransitions.erase(recentTransitions.begin());
			return true;
		}
	};
}
