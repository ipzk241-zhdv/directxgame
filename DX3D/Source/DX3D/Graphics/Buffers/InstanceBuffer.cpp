#include <DX3D/Graphics/Buffers/InstanceBuffer.h>
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace dx3d
{
    InstanceBuffer::InstanceBuffer(const InstanceBufferDesc& iDesc, const GraphicsResourceDesc& gDesc)
        : GraphicsResource(gDesc), m_stride(iDesc.stride)
    {
        if (!m_stride || !iDesc.maxInstances)
            throw std::invalid_argument("Instance count and stride must be positive");
        resize(iDesc.maxInstances);
    }

    void InstanceBuffer::resize(unsigned int required)
    {
        if (required <= m_maxInstances) return;

        const auto limit = (std::numeric_limits<UINT>::max)() / m_stride;
        if (required > limit)
            throw std::length_error("Instance buffer exceeds D3D11 byte width");

        const auto capacity = m_maxInstances <= limit / 2
            ? std::max(required, m_maxInstances * 2) : required;

        D3D11_BUFFER_DESC desc{};
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.ByteWidth = m_stride * capacity;
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

        Microsoft::WRL::ComPtr<ID3D11Buffer> replacement;
        DX3D_GRAPHICS_LOG_THROW_ON_FAIL(
            m_device.CreateBuffer(&desc, nullptr, &replacement),
            "Failed to allocate buffer for {} instances", capacity);

        m_buffer = std::move(replacement);
        m_maxInstances = capacity;
    }

    unsigned int InstanceBuffer::getMaxInstances() const noexcept { return m_maxInstances; }
    unsigned int InstanceBuffer::getStride() const noexcept { return m_stride; }
}
