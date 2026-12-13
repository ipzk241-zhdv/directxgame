#include <DX3D/Graphics/Environment/SkyboxRenderer.h>
#include <DX3D/Graphics/Environment/Starfield.h>
#include <DX3D/Graphics/Core/GraphicsDevice.h>
#include <DX3D/Graphics/Core/DeviceContext.h>
#include <DX3D/Graphics/GraphicsLogUtils.h>

namespace dx3d
{
    using Microsoft::WRL::ComPtr;

    namespace
    {
        ComPtr<ID3D11ShaderResourceView> uploadCube(ID3D11Device& device, const Starfield::Faces& faces)
        {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = desc.Height = Starfield::FaceSize;
            desc.ArraySize = Starfield::FaceCount;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
            desc.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE | D3D11_RESOURCE_MISC_GENERATE_MIPS;

            ComPtr<ID3D11Texture2D> texture;
            DX3D_GRAPHICS_LOG_THROW_ON_FAIL(device.CreateTexture2D(&desc, nullptr, &texture),
                "Cannot allocate starfield cubemap");
            // MipLevels = 0 requests the full chain. Query its length for the face stride.
            texture->GetDesc(&desc);
            ComPtr<ID3D11DeviceContext> immediate;
            device.GetImmediateContext(&immediate);
            for (UINT i = 0; i < desc.ArraySize; ++i)
            {
                const UINT index = D3D11CalcSubresource(0, i, desc.MipLevels);
                immediate->UpdateSubresource(texture.Get(), index, nullptr, faces[i].data(),
                    desc.Width * sizeof(Starfield::Pixel), 0);
            }

            D3D11_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format = desc.Format;
            view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE;
            view.TextureCube.MipLevels = desc.MipLevels;
            ComPtr<ID3D11ShaderResourceView> cube;
            DX3D_GRAPHICS_LOG_THROW_ON_FAIL(device.CreateShaderResourceView(texture.Get(), &view, &cube),
                "Cannot create starfield view");
            immediate->GenerateMips(cube.Get());
            return cube;
        }
    }

    SkyboxRenderer::SkyboxRenderer(GraphicsDevice& device, GraphicsPipelineStatePtr pipeline)
        : m_pipeline(std::move(pipeline)),
          m_camera(device.createConstantBuffer({ nullptr, sizeof(DirectX::XMFLOAT4X4) })),
          m_cube(uploadCube(*device.getD3D11Device(), Starfield::loadOrBake("Cache/Starfield/sky.bin"))),
          m_sampler(device.createSampler())
    {
    }

    void SkyboxRenderer::draw(DeviceContext& context, const DirectX::XMFLOAT4X4& view,
        const DirectX::XMFLOAT4X4& projection) const
    {
        using namespace DirectX;
        auto rotation = XMLoadFloat4x4(&view);
        rotation.r[3] = XMVectorSet(0, 0, 0, 1); // Distant stars have no camera parallax.
        XMFLOAT4X4 clipToWorld;
        XMStoreFloat4x4(&clipToWorld, XMMatrixInverse(nullptr, rotation * XMLoadFloat4x4(&projection)));

        context.setGraphicsPipelineState(*m_pipeline);
        context.updateConstantBuffer(*m_camera, &clipToWorld, sizeof(clipToWorld));
        context.setVSConstantBuffer(*m_camera, 0);
        context.setPSTexture(m_cube.Get(), 0);
        context.setPSSampler(m_sampler.Get(), 0);
        auto* commands = context.getD3D11Context();
        commands->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        commands->Draw(3, 0);
        context.setPSTexture(nullptr, 0);
    }
}
