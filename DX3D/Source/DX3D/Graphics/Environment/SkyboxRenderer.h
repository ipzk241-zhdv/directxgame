#pragma once
#include <DX3D/Core/Common.h>
#include <DirectXMath.h>
#include <d3d11.h>
#include <wrl/client.h>

namespace dx3d
{
    class SkyboxRenderer
    {
    public:
        SkyboxRenderer(GraphicsDevice& device, GraphicsPipelineStatePtr pipeline);
        void draw(DeviceContext& context, const DirectX::XMFLOAT4X4& view,
            const DirectX::XMFLOAT4X4& projection) const;

    private:
        GraphicsPipelineStatePtr m_pipeline;
        ConstantBufferPtr m_camera;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_cube;
        Microsoft::WRL::ComPtr<ID3D11SamplerState> m_sampler;
    };
}
