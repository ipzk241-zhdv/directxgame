#pragma once
#include <DX3D/Graphics/Core/GraphicsDevice.h>
#include <DX3D/Graphics/Core/DeviceContext.h>
#include <DX3D/Graphics/Core/SwapChain.h>
#include <DX3D/Graphics/Rendering/RenderSystem.h>
#include <DX3D/InputSystem/Camera.h>
#include <DX3D/Graphics/Importers/AssetManager.h>
#include <DirectXMath.h>
#include <DX3D/InputSystem/InputSystem.h>
#include <DX3D/Graphics/Buffers/InstanceBuffer.h>
#include <DX3D/Core/Common.h>
#include <DX3D/Game/RuntimeWorld.h>

#include <functional>
#include <vector>
#include <unordered_map>

namespace dx3d
{
    class SkyboxRenderer;
    class GraphicsEngine final : public Base
    {
    public:
        explicit GraphicsEngine(const GraphicsEngineDesc& desc);
        virtual ~GraphicsEngine() override;

        GraphicsDevice& getGraphicsDevice() noexcept { return *m_graphicsDevice; };
        std::shared_ptr<GraphicsDevice> getGraphicsDevicePtr() const noexcept { return m_graphicsDevice; }
        LightManager* getLightManager() const noexcept { return m_renderSystem->getLightManager(); }
        RenderSystem& getRenderSystem() const noexcept { return *m_renderSystem; }

        void beginSphereOfInfluenceDebugPass(DeviceContext& context) const;
        void drawBodyHalo(DeviceContext& context, const ModelGPU& model, const DirectX::XMFLOAT4X4& world,
            const Material& material, const DirectX::XMFLOAT4X4& view, const DirectX::XMFLOAT4X4& projection) const;
        void beginLineDebugPass(DeviceContext& context, float pixelWidth = 2.0f) const;

        void render(RuntimeWorld& world, Camera& camera, SwapChain& swapChain, bool vsync,
            const std::function<void()>& onGUI,
            const std::function<void(DeviceContext&, const DirectX::XMFLOAT4X4&, const DirectX::XMFLOAT4X4&)>& onDrawDebug = nullptr);
        
        void initUI(void* hwnd);

    private:
        void compileShaders();
        void initializeThreading();
        void executeSingleDraws(SwapChain& swapChain);
        void executeInstancedDraws(SwapChain& swapChain);

    private:
        std::shared_ptr<GraphicsDevice> m_graphicsDevice{};
        DeviceContextPtr m_deviceContext{};
        std::unique_ptr<SkyboxRenderer> m_skybox;
        GraphicsPipelineStatePtr m_glowPipeline;
        ConstantBufferPtr m_glowBuffer;
        GraphicsPipelineStatePtr m_pipeline{};
        GraphicsPipelineStatePtr m_instancedPipeline{};
        std::shared_ptr<InstanceBuffer> m_instanceBuffer{};
        std::shared_ptr<dx3d::GraphicsPipelineState> m_linePipeline;
        ConstantBufferPtr m_lineStyle;
        std::shared_ptr<dx3d::GraphicsPipelineState> m_sphereOfInfluencePipeline;
        std::unique_ptr<RenderSystem> m_renderSystem;
        std::vector<DeviceContextPtr> m_deferredContexts;
    };
}
