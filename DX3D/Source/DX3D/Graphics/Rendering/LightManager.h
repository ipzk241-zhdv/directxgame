#pragma once
#include <DirectXMath.h>
#include <vector>
#include <span>
#include <memory>

#include <DX3D/InputSystem/InputListener.h>
#include <DX3D/InputSystem/InputSystem.h>
#include <DX3D/Graphics/Resources/Light.h>
#include <DX3D/Graphics/Buffers/StructuredBuffer.h>
#include <DX3D/Math/RenderSpace.h>

namespace dx3d
{
    class GraphicsDevice;
    class DeviceContext;

    class LightManager : InputListener
    {
    public:
        // Matches lightViewProj[MAX_LIGHTS] in Basic.hlsl.
        static constexpr size_t MaxLightMatrices = 64;

        explicit LightManager(std::shared_ptr<GraphicsDevice> device);
        ~LightManager() override;
        LightManager(const LightManager&) = delete;
        LightManager& operator=(const LightManager&) = delete;

        void clear();

        ID3D11DepthStencilView* getShadowDSV(int index) const {
            if (index >= 0 && index < m_shadowDSVs.size())
                return m_shadowDSVs[index].Get();
            return nullptr;
        }

        UINT getShadowMapSize() const { return m_shadowMapSize; }

        ID3D11ShaderResourceView* getShadowSRV() const { return m_shadowArraySRV.Get(); }

        void addDirectional(const DirectX::XMFLOAT3& dir,
            const DirectX::XMFLOAT3& color,
            float intensity,
            bool shadows, bool fallbackOnly = false);

        void addPoint(const Vec3d& pos, const DirectX::XMFLOAT3& color, float range, float intensity);

        void addSpot(const dx3d::Vec3d& pos, const DirectX::XMFLOAT3& dir, float angleDegrees,
            const DirectX::XMFLOAT3& color, float range, float intensity, bool shadows);

        void prepareFrame(DeviceContext& context, const RenderSpace& space, std::span<const StarLight> stars);
        void bind(DeviceContext& context, unsigned slot);

        const std::vector<Light>& getFrameLights() const { return m_frameLights; }
        int gpuLightCount() const { return static_cast<int>(m_gpuLights.size()); }

    private:
        void initShadowArray(UINT size, UINT numSlices);
        void addLight(Light light, bool shadows);

        void onKeyUp(int key) override;
        void onKeyDown(int) override {}
        void onKeyPress(int) override {}
        void onMouseMove(Point) override {}
        void onMouseDown(int) override {}
        void onMouseUp(int) override {}
        void onMouseWheel(int) override {}

        std::shared_ptr<GraphicsDevice> m_device;
        std::shared_ptr<StructuredBuffer> m_gpuBuffer;
        std::vector<Light> m_lights;
        std::vector<Light> m_frameLights;
        std::vector<LightGPU> m_gpuLights;
        unsigned m_shadowCount = 0;

        UINT m_shadowMapSize = 2048;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_shadowArraySRV;
        std::vector<Microsoft::WRL::ComPtr<ID3D11DepthStencilView>> m_shadowDSVs;
    };
}
