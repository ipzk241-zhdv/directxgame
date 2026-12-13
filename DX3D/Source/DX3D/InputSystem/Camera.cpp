#include <DX3D/InputSystem/Camera.h>
#include <DX3D/Math/Vec3d.h>
#include <Windows.h>
#include <algorithm>
#include <cmath>

#include <DX3D/Graphics/GraphicsLogUtils.h>

using namespace DirectX;

namespace dx3d
{
	Camera::Camera()
	{
		updateViewMatrix();
		setPerspective(degToRad(90.0f), 16.0f / 9.0f, 0.1f);
	}

	void Camera::setPerspective(float fov, float aspect, float zNear, float zFar)
	{
		if (std::isinf(zFar)) {
			// Infinite reversed-Z: clip.z = near, clip.w = view distance.
			// Depth approaches zero without clipping the distant solar system.
			const float y = 1.0f / std::tan(fov * 0.5f);
			m_proj = XMFLOAT4X4(
				y / aspect, 0, 0, 0,
				0, y, 0, 0,
				0, 0, 0, 1,
				0, 0, zNear, 0);
			return;
		}
		XMStoreFloat4x4(&m_proj, XMMatrixPerspectiveFovLH(fov, aspect, zFar, zNear));
	}

	void Camera::setScreenSize(float width, float height)
	{
		if (height <= 0.0f) return;

		float aspect = width / height;

		setPerspective(degToRad(90.0f), aspect, 0.1f);
	}

	void Camera::updateViewMatrix()
	{
		double cosPitch = cos((double)m_pitch);
		double sinPitch = sin((double)m_pitch);
		double cosYaw = cos((double)m_yaw);
		double sinYaw = sin((double)m_yaw);

		m_forward = Vec3d(
			cosPitch * sinYaw,
			sinPitch,
			-cosPitch * cosYaw
		).normalized();

		if (m_isOrbiting)
		{
			m_position = m_orbitTarget - (m_forward * m_orbitDistance);
			// Keep the focus at a stable depth as we zoom across orders of magnitude.
			if (isMap()) m_worldUnitsPerUnit = m_orbitDistance / 200.0;
		}

		XMVECTOR eye = XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f);
		XMVECTOR at = XMVectorSet((float)m_forward.x, (float)m_forward.y, (float)m_forward.z, 0.0f);
		XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);

		XMMATRIX V = XMMatrixLookAtLH(eye, eye + at, up);
		XMStoreFloat4x4(&m_view, V);
	}

	void Camera::update()
	{
		if (m_isOrbiting) return;

		double dt = (float)Time::Instance()->deltaTime();
		double move = renderSpace().worldLength(m_speed * dt);

		Vec3d fwd(m_forward.x, m_forward.y, m_forward.z);
		Vec3d up(0.0, 1.0, 0.0);
		Vec3d right = Vec3d::Cross(up, fwd).normalized();

		m_position += fwd * (m_moveForward * move);
		m_position += right * (m_moveRight * move);
		m_position += up * (m_moveUp * move);

		updateViewMatrix();
	}

	void Camera::screenPointToRay(int mouseX, int mouseY, int screenW, int screenH, Vec3d& outOrigin, XMVECTOR& outDir) const
	{
		if (screenW == 0 || screenH == 0) return;

		float vx = (2.0f * mouseX / screenW - 1.0f);
		float vy = (-2.0f * mouseY / screenH + 1.0f);

		XMMATRIX P = XMLoadFloat4x4(&m_proj);
		vx /= XMVectorGetX(P.r[0]);
		vy /= XMVectorGetY(P.r[1]);

		XMMATRIX V = XMLoadFloat4x4(&m_view);
		XMMATRIX invV = XMMatrixInverse(nullptr, V);

		outOrigin = m_position + dx3d::Vec3d(
			XMVectorGetX(invV.r[3]),
			XMVectorGetY(invV.r[3]),
			XMVectorGetZ(invV.r[3])
		);

		XMVECTOR dir = XMVectorSet(
			vx * XMVectorGetX(invV.r[0]) + vy * XMVectorGetX(invV.r[1]) + XMVectorGetX(invV.r[2]),
			vx * XMVectorGetY(invV.r[0]) + vy * XMVectorGetY(invV.r[1]) + XMVectorGetY(invV.r[2]),
			vx * XMVectorGetZ(invV.r[0]) + vy * XMVectorGetZ(invV.r[1]) + XMVectorGetZ(invV.r[2]),
			0.0f
		);

		outDir = XMVector3Normalize(dir);
	}

	void Camera::onKeyDown(int key)
	{
		if (key == VK_SHIFT)
			m_speed *= 5;
	}

	void Camera::onKeyUp(int key)
	{
		if ((char)key == 'W' || (char)key == 'S') m_moveForward = 0;
		if ((char)key == 'A' || (char)key == 'D') m_moveRight = 0;
		if (key == VK_SPACE || key == VK_CONTROL) m_moveUp = 0;

		if (key == VK_SHIFT)
			m_speed /= 5;
	}

	void Camera::onKeyPress(int key)
	{
		float dt = (float)Time::Instance()->deltaTime();

		if ((char)key == 'W') m_moveForward = 1;
		if ((char)key == 'S') m_moveForward = -1;

		if ((char)key == 'D') m_moveRight = 1;
		if ((char)key == 'A') m_moveRight = -1;

		if (key == VK_SPACE)   m_moveUp = 1;
		if (key == VK_CONTROL) m_moveUp = -1;

		if ((char)key == 'I') m_pitch += m_sensitivity * 10 * dt;
		if ((char)key == 'K') m_pitch -= m_sensitivity * 10 * dt;
		if ((char)key == 'J') m_yaw += m_sensitivity * 10 * dt;
		if ((char)key == 'L') m_yaw -= m_sensitivity * 10 * dt;
	}

	void Camera::onMouseMove(Point deltaMouse)
	{
		MouseState ms = InputSystem::get()->getMouseState();

		if (ms.rightButton) {
			m_yaw -= deltaMouse.x * m_sensitivity * 0.01f;
			m_pitch -= deltaMouse.y * m_sensitivity * 0.01f;
		}

		const float limit = 1.55f;
		if (m_pitch > limit) m_pitch = limit;
		if (m_pitch < -limit) m_pitch = -limit;

		updateViewMatrix();
	}

	void Camera::onMouseDown(int) {}
	void Camera::onMouseUp(int) {}
	

	void Camera::onMouseWheel(int delta)
	{
		if (InputSystem::get()->isMouseKeyDown(1))
		{
			m_speed += delta;
			return;
		}
		if (m_isOrbiting)
		{
			if (isMap() || isFlight()) {
				const double zoom = std::pow(0.76, static_cast<double>(delta) / WHEEL_DELTA);
				m_orbitDistance = std::clamp(m_orbitDistance * zoom, m_minOrbitDistance,
					std::max(m_minOrbitDistance, 1.0e14));
			} else {
				m_orbitDistance = std::max(1.0, m_orbitDistance - delta * m_speed * 0.01);
			}
			updateViewMatrix();
		}
	}

	void Camera::focusMap(const Vec3d& target, double radius, double framingRadius)
	{
		if (m_viewMode == ViewMode::Scene) {
			m_beforeMap = {m_position, m_pitch, m_yaw, m_speed};
			m_pitch = -0.52f;
			m_yaw = 0.75f;
			m_speed = 70.0f;
		}
		m_viewMode = ViewMode::Map;
		m_isOrbiting = true;
		m_orbitTarget = target;
		m_minOrbitDistance = std::max(1.0, 1.05 * radius);
		m_orbitDistance = std::max(10.0, 4.0 * std::max(radius, framingRadius));
		updateViewMatrix();
	}

	void Camera::focusFlight(const Vec3d& target, double radius, const Vec3d& lookDirection)
	{
		if (isMap()) {
			m_savedMap = {{m_position, m_pitch, m_yaw, m_speed}, m_orbitTarget,
				m_orbitDistance, m_minOrbitDistance, m_worldUnitsPerUnit, m_isOrbiting};
		} else if (!isFlight()) return;

		m_viewMode = ViewMode::Flight;
		m_worldUnitsPerUnit = 1.0; // One render unit per metre, still camera-relative.
		m_isOrbiting = true;
		m_orbitTarget = target;
		m_minOrbitDistance = std::max(radius * 1.05, radius + 0.2);
		m_orbitDistance = std::max(1.0, 4.0 * radius);
		if (lookDirection.magnitude() > 0) {
			const auto dir = lookDirection.normalized();
			m_pitch = std::clamp(static_cast<float>(std::asin(dir.y)), -1.55f, 1.55f);
			m_yaw = static_cast<float>(std::atan2(dir.x, -dir.z));
		}
		updateViewMatrix();
	}

	void Camera::returnToMap()
	{
		if (!isFlight()) return;
		m_viewMode = ViewMode::Map;
		m_position = m_savedMap.pose.position;
		m_pitch = m_savedMap.pose.pitch;
		m_yaw = m_savedMap.pose.yaw;
		m_speed = m_savedMap.pose.speed;
		m_orbitTarget = m_savedMap.target;
		m_orbitDistance = m_savedMap.distance;
		m_minOrbitDistance = m_savedMap.minDistance;
		m_worldUnitsPerUnit = m_savedMap.scale;
		m_isOrbiting = m_savedMap.following;
		updateViewMatrix();
	}

	void Camera::leaveMap()
	{
		if (m_viewMode == ViewMode::Scene) return;
		m_viewMode = ViewMode::Scene;
		m_isOrbiting = false;
		m_worldUnitsPerUnit = 1.0;
		m_position = m_beforeMap.position;
		m_pitch = m_beforeMap.pitch;
		m_yaw = m_beforeMap.yaw;
		m_speed = m_beforeMap.speed;
		updateViewMatrix();
	}

	void Camera::setOrbitMode(bool enabled)
	{
		m_isOrbiting = enabled;
		if (enabled)
		{
			Vec3d diff = m_position - m_orbitTarget;
			m_orbitDistance = diff.magnitude();

			if (m_orbitDistance < 2.0) m_orbitDistance = 10.0;
		}
		updateViewMatrix();
	}

	void Camera::setOrbitTarget(const Vec3d& target)
	{
		m_orbitTarget = target;
		if (m_isOrbiting) updateViewMatrix();
	}
}
