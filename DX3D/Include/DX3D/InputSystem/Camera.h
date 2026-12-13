#pragma once
#include <DirectXMath.h>
#include <limits>
#include <DX3D/Core/Time.h>
#include <DX3D/InputSystem/InputListener.h>
#include <DX3D/InputSystem/InputSystem.h>
#include <DX3D/Math/RenderSpace.h>

namespace dx3d
{
	using namespace DirectX;

	class Camera final : public InputListener
	{
	public:
		Camera();

		void update();

		const XMFLOAT4X4& getViewMatrix() const noexcept { return m_view; }
		const XMFLOAT4X4& getProjectionMatrix() const noexcept { return m_proj; }

		void setPerspective(float fov, float aspect, float zNear, float zFar = std::numeric_limits<float>::infinity());
		
		void setPosition(const dx3d::Vec3d& pos) { m_position = pos; updateViewMatrix(); }
		void setPosition(double x, double y, double z) { m_position = dx3d::Vec3d(x, y, z); updateViewMatrix(); }
		dx3d::Vec3d getPosition() const noexcept { return m_position; }

		void setScreenSize(float width, float height);

		void onKeyDown(int key) override;
		void onKeyUp(int key) override;
		void onKeyPress(int key) override;
		void onMouseMove(Point deltaMouse) override;
		void onMouseDown(int button) override;
		void onMouseUp(int button) override;
		void onMouseWheel(int delta) override;

		RenderSpace renderSpace() const noexcept { return {m_position, m_worldUnitsPerUnit}; }
		void focusMap(const Vec3d& target, double radius, double framingRadius = 0.0);
		void leaveMap();
		bool isMap() const noexcept { return m_viewMode == ViewMode::Map; }
		bool isFlight() const noexcept { return m_viewMode == ViewMode::Flight; }
		void focusFlight(const Vec3d& target, double radius, const Vec3d& lookDirection);
		void returnToMap();
		double orbitDistance() const noexcept { return m_orbitDistance; }
		double worldPerPixel(const Vec3d& point, float viewportHeight) const {
			return viewportHeight > 0 && m_proj._22 > 0
				? 2.0 * Vec3d::Distance(point, m_position) / (viewportHeight * m_proj._22) : 0.0;
		}

		void setOrbitTarget(const Vec3d& target);
		void setOrbitMode(bool enabled);
		bool isOrbiting() const noexcept { return m_isOrbiting; }

		void screenPointToRay(int mouseX, int mouseY, int screenW, int screenH, Vec3d& outOrigin, DirectX::XMVECTOR& outDir) const;

		static constexpr float degToRad(float deg) { return deg * 3.1415926535f / 180.0f; }

	public:
		float m_speed{ 2.0f };

	private:
		void updateViewMatrix();

	private:
		Vec3d m_position{ 0, 0, 0 };
		Vec3d m_forward{ 0, 0, 1 };

		XMFLOAT4X4 m_view;
		XMFLOAT4X4 m_proj;

		float m_yaw{ 0.0f };
		float m_pitch{ 0.0f };
		float m_sensitivity{ 0.2f };

		int m_moveForward{ 0 };
		int m_moveRight{ 0 };
		int m_moveUp{ 0 };

		struct Pose { Vec3d position; float pitch, yaw, speed; };
		Pose m_beforeMap{};
		enum class ViewMode { Scene, Map, Flight };
		ViewMode m_viewMode = ViewMode::Scene;
		struct MapBookmark {
			Pose pose;
			Vec3d target;
			double distance, minDistance, scale;
			bool following;
		};
		MapBookmark m_savedMap{};
		double m_worldUnitsPerUnit = 1.0;
		double m_minOrbitDistance = 1.0;
		bool m_isOrbiting{ false };
		Vec3d m_orbitTarget{ 0.0f, 0.0f, 0.0f };
		double m_orbitDistance{ 15.0f };
	};
}
