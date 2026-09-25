#pragma once

#include <DX3D/Graphics/Buffers/ConstantBuffer.h>
#include <DX3D/Graphics/Buffers/IndexBuffer.h>
#include <DX3D/Graphics/Buffers/VertexBuffer.h>
#include <DX3D/Graphics/Core/DeviceContext.h>
#include <DX3D/Graphics/Core/GraphicsDevice.h>
#include <DX3D/Math/Vec3d.h>
#include <DX3D/Math/Vertex.h>

#include <DirectXMath.h>
#include <cmath>
#include <cstdint>
#include <vector>

namespace Simulator
{
    // One reusable unit sphere. Each draw only changes its transform and color.
    class SphereOfInfluenceVisualizer
    {
    public:
        void init(dx3d::GraphicsDevice& device)
        {
            constexpr uint32_t slices = 32;
            constexpr uint32_t stacks = 16;

            std::vector<dx3d::Vertex> vertices;
            vertices.reserve((slices + 1) * (stacks + 1));
            for (uint32_t stack = 0; stack <= stacks; ++stack) {
                const float v = static_cast<float>(stack) / stacks;
                const float phi = v * DirectX::XM_PI;
                for (uint32_t slice = 0; slice <= slices; ++slice) {
                    const float u = static_cast<float>(slice) / slices;
                    const float theta = u * DirectX::XM_2PI;
                    const DirectX::XMFLOAT3 position(
                        std::sin(phi) * std::cos(theta),
                        std::cos(phi),
                        std::sin(phi) * std::sin(theta));
                    vertices.emplace_back(position, DirectX::XMFLOAT4(1.f, 1.f, 1.f, 1.f));
                }
            }

            std::vector<uint32_t> indices;
            indices.reserve(slices * stacks * 6);
            for (uint32_t stack = 0; stack < stacks; ++stack) {
                for (uint32_t slice = 0; slice < slices; ++slice) {
                    const uint32_t topLeft = stack * (slices + 1) + slice;
                    const uint32_t bottomLeft = topLeft + slices + 1;
                    indices.insert(indices.end(), {
                        topLeft, bottomLeft, topLeft + 1,
                        topLeft + 1, bottomLeft, bottomLeft + 1
                    });
                }
            }

            m_vertexBuffer = device.createVertexBuffer({
                vertices.data(), static_cast<unsigned int>(vertices.size()), sizeof(dx3d::Vertex) });
            m_indexBuffer = device.createIndexBuffer({
                indices.data(), static_cast<unsigned int>(indices.size()), true });
            m_transformBuffer = device.createConstantBuffer({ nullptr, sizeof(DirectX::XMFLOAT4X4) * 3 });
            m_colorBuffer = device.createConstantBuffer({ nullptr, sizeof(DirectX::XMFLOAT4) });
        }

        void draw(dx3d::DeviceContext& context,
            const DirectX::XMFLOAT4X4& view,
            const DirectX::XMFLOAT4X4& projection,
            const dx3d::Vec3d& center,
            const dx3d::Vec3d& cameraAbsolutePosition,
            double radius,
            const DirectX::XMFLOAT4& color)
        {
            if (!m_vertexBuffer || !m_indexBuffer || !m_transformBuffer || !m_colorBuffer || radius <= 0.0) {
                return;
            }

            const dx3d::Vec3d relativeCenter = center - cameraAbsolutePosition;
            const DirectX::XMMATRIX world =
                DirectX::XMMatrixScaling(static_cast<float>(radius), static_cast<float>(radius), static_cast<float>(radius)) *
                DirectX::XMMatrixTranslation(
                    static_cast<float>(relativeCenter.x),
                    static_cast<float>(relativeCenter.y),
                    static_cast<float>(relativeCenter.z));

            DirectX::XMFLOAT4X4 matrices[3];
            DirectX::XMStoreFloat4x4(&matrices[0], DirectX::XMMatrixTranspose(world));
            DirectX::XMStoreFloat4x4(&matrices[1], DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(&view)));
            DirectX::XMStoreFloat4x4(&matrices[2], DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(&projection)));

            context.updateConstantBuffer(*m_transformBuffer, matrices, sizeof(matrices));
            context.updateConstantBuffer(*m_colorBuffer, &color, sizeof(color));
            context.setVSConstantBuffer(*m_transformBuffer, 0);
            context.setPSConstantBuffer(*m_colorBuffer, 1);
            context.setVertexBuffer(*m_vertexBuffer);
            context.setIndexBuffer(*m_indexBuffer);
            context.drawIndexedTriangleList(m_indexBuffer->getIndexCount(), 0, 0);
        }

    private:
        dx3d::VertexBufferPtr m_vertexBuffer;
        dx3d::IndexBufferPtr m_indexBuffer;
        dx3d::ConstantBufferPtr m_transformBuffer;
        dx3d::ConstantBufferPtr m_colorBuffer;
    };
}
