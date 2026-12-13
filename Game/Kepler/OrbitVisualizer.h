#pragma once
#include <Game/Kepler/OrbitData.h>
#include <DX3D/Math/RenderSpace.h>
#include <Game/Kepler/KeplerPhysics.h>
#include <DX3D/Graphics/Core/GraphicsDevice.h>
#include <DX3D/Graphics/Core/DeviceContext.h>
#include <DX3D/Graphics/Buffers/VertexBuffer.h>
#include <DX3D/Graphics/Buffers/ConstantBuffer.h>
#include <DX3D/Math/Vertex.h>
#include <vector>
#include <numbers>
#include <memory>
#include <algorithm>
#include <d3d11.h>

namespace Simulator
{
	class OrbitVisualizer
	{
	public:
		OrbitVisualizer() = default;
		~OrbitVisualizer() = default;

		void init(dx3d::GraphicsDevice& device)
		{
			m_constantBuffer = device.createConstantBuffer({ nullptr, sizeof(DirectX::XMFLOAT4X4) * 3 });
		}

		// Bound the projected sagitta (arc-to-chord error) to roughly half a
		// pixel at the body's distance. Power-of-two tiers allow buffer reuse.
		static constexpr int maxMapSegments = 8192;
		static constexpr double maxRadiusPixels = (maxMapSegments * maxMapSegments)
			/ (std::numbers::pi * std::numbers::pi);

		static int mapSegments(double radiusPixels)
		{
			int segments = 64;
			while (segments < maxMapSegments && radiusPixels * std::numbers::pi * std::numbers::pi > segments * segments)
				segments *= 2;
			return segments;
		}

		void update(dx3d::GraphicsDevice& device, OrbitData& orbitData, double worldPerPixel = 0)
		{
			const bool scaledMap = worldPerPixel > 0;
			const bool closed = !orbitData.vectorPropagation && orbitData.Eccentricity < 1;
			const int segments = !scaledMap ? 149 : closed
				? mapSegments(orbitData.SemiMajorAxis / worldPerPixel) : 2048;
			const double distance = std::max(orbitData.AttractorDistance, orbitData.PeriapsisDistance);
			const bool extend = scaledMap && !closed && distance > m_openLimit * 0.75;
			if (!orbitData.visualDirty && m_segments == segments && !extend) return;
			m_segments = segments;

			// Safeguard: The central star/root object doesn't have an orbit path.
			if (orbitData.ParentEntity == dx3d::Entity::Null || orbitData.AttractorMass <= 0.0)
			{
				m_vertexCount = 0;
				orbitData.visualDirty = false;
				return;
			}

			m_openLimit = scaledMap ? 4.0 * distance : 1500.0;
			std::vector<dx3d::Vec3d> rawPoints;

			// These points are generated in Physics-Relative Space (Offsets from the Attractor)
			Kepler::GetOrbitPoints(orbitData, rawPoints, segments + 1, {}, m_openLimit);

			updatePolyline(device, rawPoints, orbitData.orbitColor);
			orbitData.visualDirty = false;
		}

		// Local-space debug polyline, also used for sampled world trajectories.
		void updatePolyline(dx3d::GraphicsDevice& device, const std::vector<dx3d::Vec3d>& rawPoints,
			const DirectX::XMFLOAT4& color, bool lineList = false,
			const std::vector<DirectX::XMFLOAT4>* colors = nullptr)
		{
			m_lineList = lineList;
			m_vertexCount = static_cast<uint32_t>(rawPoints.size());
			if (m_vertexCount == 0) return;

			m_vertexScratch.resize(m_vertexCount);
			auto& vertices = m_vertexScratch;
			for (uint32_t i = 0; i < m_vertexCount; ++i)
			{
				vertices[i].position = DirectX::XMFLOAT3(
					static_cast<float>(rawPoints[i].x),
					static_cast<float>(rawPoints[i].y),
					static_cast<float>(rawPoints[i].z)
				);
				vertices[i].color = colors && i < colors->size() ? (*colors)[i] : color;
			}

			// Camera-scaled markers request an update every frame. Keep their
			// GPU buffer while the actual vertex data is unchanged.
			const bool unchanged = m_uploadedVertices.size() == vertices.size()
				&& std::equal(vertices.begin(), vertices.end(), m_uploadedVertices.begin(),
					[](const dx3d::Vertex& a, const dx3d::Vertex& b) {
						return a.position.x == b.position.x && a.position.y == b.position.y && a.position.z == b.position.z
							&& a.color.x == b.color.x && a.color.y == b.color.y && a.color.z == b.color.z && a.color.w == b.color.w;
					});
			if (unchanged) return;
			m_vertexBuffer = device.createVertexBuffer({ vertices.data(), sizeof(dx3d::Vertex), m_vertexCount });
			m_uploadedVertices.swap(m_vertexScratch);

		}

		void draw(dx3d::DeviceContext& context, const DirectX::XMFLOAT4X4& view, const DirectX::XMFLOAT4X4& proj, const OrbitData& orbitData, const dx3d::RenderSpace& space)
		{
			if (!m_vertexBuffer || m_vertexCount == 0 || !m_constantBuffer) return;
			const dx3d::Vec3d parentWorldPos = orbitData.absoluteWorldPosition - orbitData.positionRelativeToAttractor;

			// The vertex buffer contains world-length offsets, not absolute positions.
			const auto center = space.position(parentWorldPos);
			const float scale = space.length(1.0);
			const auto w = DirectX::XMMatrixScaling(scale, scale, scale)
				* DirectX::XMMatrixTranslation(center.x, center.y, center.z);

			DirectX::XMMATRIX v = DirectX::XMLoadFloat4x4(&view);
			DirectX::XMMATRIX p = DirectX::XMLoadFloat4x4(&proj);

			DirectX::XMFLOAT4X4 matrices[3];
			DirectX::XMStoreFloat4x4(&matrices[0], DirectX::XMMatrixTranspose(w));
			DirectX::XMStoreFloat4x4(&matrices[1], DirectX::XMMatrixTranspose(v));
			DirectX::XMStoreFloat4x4(&matrices[2], DirectX::XMMatrixTranspose(p));

			context.updateConstantBuffer(*m_constantBuffer, matrices, sizeof(DirectX::XMFLOAT4X4) * 3);
			context.setVSConstantBuffer(*m_constantBuffer, 0);

			auto d3dContext = context.getD3D11Context();
			d3dContext->IASetPrimitiveTopology(m_lineList ? D3D11_PRIMITIVE_TOPOLOGY_LINELIST : D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);

			UINT stride = sizeof(dx3d::Vertex);
			UINT offset = 0;
			ID3D11Buffer* rawBuffer = m_vertexBuffer->get();
			d3dContext->IASetVertexBuffers(0, 1, &rawBuffer, &stride, &offset);

			d3dContext->Draw(m_vertexCount, 0);

			d3dContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		}

	private:
		std::vector<dx3d::Vertex> m_uploadedVertices, m_vertexScratch;
		std::shared_ptr<dx3d::VertexBuffer> m_vertexBuffer;
		std::shared_ptr<dx3d::ConstantBuffer> m_constantBuffer;
		uint32_t m_vertexCount = 0;
		bool m_lineList = false;
		int m_segments = 0;
		double m_openLimit = 0;
	};
}
