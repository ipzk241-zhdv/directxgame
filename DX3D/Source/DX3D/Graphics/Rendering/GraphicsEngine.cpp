#include <DX3D/Graphics/Rendering/GraphicsEngine.h>
#include <DX3D/Graphics/Environment/SkyboxRenderer.h>
#include <DX3D/Graphics/Core/GraphicsDevice.h>
#include <DX3D/Graphics/Core/DeviceContext.h>
#include <DX3D/Graphics/Core/SwapChain.h>
#include <DX3D/Graphics/GraphicsLogUtils.h>
#include <DX3D/Graphics/Resources/Texture2D.h>
#include <DX3D/Core/Time.h>
#include <DX3D/Core/JobSystem.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>
#include <imgui.h>
#include <algorithm>
#include <thread>
#include <DirectXMath.h>
#include <fstream>
#include <cmath>

using namespace DirectX;

namespace dx3d
{
	namespace
	{
		struct GlowData
		{
			XMFLOAT4X4 projection;
			XMFLOAT3 center;
			float projectedRadius;
			XMFLOAT3 color;
			float width;
			XMFLOAT4X4 inverseView;
			XMFLOAT3 worldCenter;
			float radius;
			int lightCount;
			int atmosphere;
			float padding[2];
		};

		static std::string loadFileText(const std::string& path)
		{
			std::ifstream file(path);
			if (!file.is_open())
				DX3D_LOG_THROW_ERROR("Failed to open file: {}", path);
			return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
		}

		// Read each HLSL file once, even when several stages share it.
		struct ShaderSource {
			const char* name;
			std::string code;

			explicit ShaderSource(const char* file)
				: name(file), code(loadFileText(std::string("DX3D/Assets/Shaders/") + file)) {}

			ShaderBinaryPtr compile(GraphicsDevice& device, ShaderType type, const char* entry) const {
				return device.compileShader({name, code.c_str(), code.size(), entry, type});
			}

			auto vertexSignature(GraphicsDevice& device) const {
				auto shader = compile(device, ShaderType::VertexShader, "VSMain");
				return device.createVertexShaderSignature({shader});
			}
		};
	}

	GraphicsEngine::GraphicsEngine(const GraphicsEngineDesc& desc) : Base(desc.base)
	{
		m_graphicsDevice = std::make_shared<GraphicsDevice>(GraphicsDeviceDesc{});
		m_deviceContext = m_graphicsDevice->createDeviceContext();

		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		ImGui::StyleColorsDark();

		m_renderSystem = std::make_unique<RenderSystem>(m_graphicsDevice, m_deviceContext);
		compileShaders();
		initializeThreading();

		m_renderSystem->setPipeline(m_pipeline);
		m_renderSystem->setInstancedPipeline(m_instancedPipeline);
	}

	GraphicsEngine::~GraphicsEngine()
	{
		ImGui_ImplDX11_Shutdown();
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
	}

	void GraphicsEngine::initUI(void* hwnd)
	{
		ImGui_ImplWin32_Init(static_cast<HWND>(hwnd));
		ImGui_ImplDX11_Init(m_graphicsDevice->getD3D11Device(),
			m_graphicsDevice->immediateContext());
	}

	void GraphicsEngine::render(
		RuntimeWorld& world,
		Camera& camera,
		SwapChain& swapChain,
		bool vsync,
		const std::function<void()>& onGUI,
		const std::function<void(DeviceContext&, const DirectX::XMFLOAT4X4&, const DirectX::XMFLOAT4X4&)>& onDrawDebug)
	{
		ImGui_ImplDX11_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();

		// GUI Callback
		if (onGUI) {
			onGUI();
		}

		camera.update();
		const XMFLOAT4X4& view = camera.getViewMatrix();
		const XMFLOAT4X4& proj = camera.getProjectionMatrix();

		m_renderSystem->setCameraMatrices(view, proj);
		// Editor actions run during onGUI and may have just created or edited an entity.
		// Synchronize those transforms before the visibility system reads world-space bounds.
		if (world.transforms.hasDirtyTransforms()) {
			world.transforms.updateWorldTransforms();
		}
		world.visibility.update(world.transforms, world.renderables, camera);
		m_renderSystem->buildBatches(world.visibility.getVisibleProxies(), world.visibility.getShadowProxies());
		m_renderSystem->renderShadows(*m_instanceBuffer, camera, world.visibility.getStarLights());

		m_renderSystem->beginFrame(swapChain, { 0.2f, 0.2f, 0.2f, 1.0f });

		executeSingleDraws(swapChain);
		executeInstancedDraws(swapChain);
		m_skybox->draw(*m_deviceContext, view, proj);
		for (const auto& proxy : world.visibility.getVisibleProxies())
		{
			if (proxy.materialOverride)
				drawBodyHalo(*m_deviceContext, *proxy.model, proxy.world, *proxy.materialOverride, view, proj);
		}

		// Debug geometry is rendered after opaque scene geometry. This lets
		// transparent debug volumes blend over distant objects while the depth
		// buffer still hides portions behind nearer opaque surfaces.
		if (onDrawDebug) {
			beginLineDebugPass(*m_deviceContext);
			onDrawDebug(*m_deviceContext, view, proj);
		}

		// Submit the scene first. ImGui updates subregions of its font atlas,
		// which must not use UpdateSubresource on a deferred context.
		m_graphicsDevice->executeCommandList(*m_deviceContext);
		auto* immediate = m_graphicsDevice->immediateContext();
		immediate->OMSetRenderTargets(1, swapChain.m_rtv.GetAddressOf(), nullptr);
		ImGui::Render();
		ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
		immediate->OMSetRenderTargets(0, nullptr, nullptr);
		swapChain.present(vsync);
	}

	void GraphicsEngine::drawBodyHalo(DeviceContext& context, const ModelGPU& model, const XMFLOAT4X4& world,
		const Material& material, const XMFLOAT4X4& view, const XMFLOAT4X4& projection) const
	{
		if (material.star) {
			if (material.glow <= 0) return;
		} else if (!material.smoothSphere || material.unlit || material.atmosphere <= 0 ||
			m_renderSystem->mipMode == RenderSystem::MipMode::ShowLevels) return;
		const auto& bounds = model.boundingBox;
		const auto transform = XMLoadFloat4x4(&world);
		const float scale = XMVectorGetX(XMVector3Length(transform.r[0]));
		const float radius = 0.5f * (bounds.max.x - bounds.min.x) * scale;
		const auto center = XMVector3TransformCoord(transform.r[3], XMLoadFloat4x4(&view));
		const float distanceSq = XMVectorGetX(XMVector3LengthSq(center));
		if (radius <= 0 || distanceSq <= radius * radius) return;

		// Project the sphere's tangent cone onto a plane through its center.
		// Using just the mesh radius would leave the glow too small up close.
		GlowData data{};
		data.projection = projection;
		XMStoreFloat3(&data.center, center);
		data.projectedRadius = radius * std::sqrt(distanceSq / (distanceSq - radius * radius));
		if (material.star) {
			XMStoreFloat3(&data.color, XMVectorScale(XMLoadFloat3(&material.diffuseColor), material.glow));
			data.width = material.glowWidth;
		} else {
			data.atmosphere = 1;
			data.width = material.atmosphereWidth;
			XMStoreFloat3(&data.color, XMVectorScale(XMLoadFloat3(&material.atmosphereColor), material.atmosphere));
			XMStoreFloat3(&data.worldCenter, transform.r[3]);
			data.radius = radius;
			XMStoreFloat4x4(&data.inverseView, XMMatrixTranspose(XMLoadFloat4x4(&view)));
			data.lightCount = getLightManager()->gpuLightCount();
			getLightManager()->bind(context, 1);
		}
		context.setGraphicsPipelineState(*m_glowPipeline);
		context.updateConstantBuffer(*m_glowBuffer, &data, sizeof(data));
		context.setVSConstantBuffer(*m_glowBuffer, 0);
		context.setPSConstantBuffer(*m_glowBuffer, 0);
		context.drawTriangleList(6, 0);
	}

	void GraphicsEngine::executeSingleDraws(SwapChain& swapChain)
	{
		const auto& items = m_renderSystem->getSingleDrawObjects();
		const auto count = static_cast<uint32_t>(items.size());
		if (!count) return;

		auto drawRange = [&](DeviceContext& context, uint32_t first, uint32_t end)
		{
			for (auto i = first; i < end; ++i)
			{
				const auto& item = items[i];
				m_renderSystem->drawModel(context, *item.model, *item.objectCB, item.worldMatrix, item.materialOverride);
			}
		};

		constexpr uint32_t minimumBatch = 250;
		const auto workers = static_cast<uint32_t>(m_deferredContexts.size());
		if (count <= minimumBatch || workers < 2)
		{
			// beginFrame already prepared the main recording context.
			drawRange(*m_deviceContext, 0, count);
			return;
		}

		// A deferred context must never be recorded by two jobs at once.
		const auto batchSize = std::max(minimumBatch, (count + workers - 1) / workers);
		const auto batches = (count + batchSize - 1) / batchSize;
		JobSystem::Dispatch(count, batchSize, [&](JobDispatchArgs args)
		{
			auto& context = *m_deferredContexts[args.groupIndex];
			context.setViewportSize(swapChain.getSize());
			context.setRenderTarget(swapChain);
			m_renderSystem->beginModelPass(context);
			drawRange(context, args.jobIndex, std::min(count, args.jobIndex + batchSize));
		});
		JobSystem::Wait();

		// Only the immediate context can execute command lists. Submit the
		// shadows, clear and frame uploads before any worker consumes them.
		m_graphicsDevice->executeCommandList(*m_deviceContext);
		for (uint32_t i = 0; i < batches; ++i)
			m_graphicsDevice->executeCommandList(*m_deferredContexts[i]);
	}

	void GraphicsEngine::executeInstancedDraws(SwapChain& swapChain)
	{
		m_deviceContext->setRenderTarget(swapChain);
		m_deviceContext->setViewportSize(swapChain.getSize());
		m_renderSystem->drawInstancedBatches(*m_deviceContext, *m_instanceBuffer);
	}

	void GraphicsEngine::beginSphereOfInfluenceDebugPass(DeviceContext& context) const
	{
		context.setGraphicsPipelineState(*m_sphereOfInfluencePipeline);
	}

	void GraphicsEngine::beginLineDebugPass(DeviceContext& context, float pixelWidth) const
	{
		context.setGraphicsPipelineState(*m_linePipeline);
		D3D11_VIEWPORT viewport{};
		UINT count = 1;
		context.getD3D11Context()->RSGetViewports(&count, &viewport);
		const DirectX::XMFLOAT4 style(viewport.Width > 0 ? viewport.Width : 1,
			viewport.Height > 0 ? viewport.Height : 1, pixelWidth, 0);
		context.updateConstantBuffer(*m_lineStyle, &style, sizeof(style));
		context.setGSConstantBuffer(*m_lineStyle, 1);
	}

	void GraphicsEngine::compileShaders()
	{
		auto& device = *m_graphicsDevice;

		// Single and instanced draws share a pixel shader.
		const ShaderSource lighting("CelestialLighting.hlsl");
		ShaderSource basic("Basic.hlsl");
		basic.code = lighting.code + "\n" + basic.code;
		auto vertex = basic.vertexSignature(device);
		auto pixel = basic.compile(device, ShaderType::PixelShader, "PSMain");
		m_pipeline = device.createGraphicsPipelineState({*vertex, *pixel});
		auto instanced = ShaderSource("BasicInstancedVS.hlsl").vertexSignature(device);
		m_instancedPipeline = device.createGraphicsPipelineState({*instanced, *pixel});
		ShaderSource star("Star.hlsl");
		star.code = basic.code + "\n" + star.code;
		auto starPixel = star.compile(device, ShaderType::PixelShader, "StarPS");
		m_renderSystem->setStarPipelines(device.createGraphicsPipelineState({*vertex, *starPixel}),
			device.createGraphicsPipelineState({*instanced, *starPixel}));

		ShaderSource glow("StarGlow.hlsl");
		glow.code = lighting.code + "\n" + glow.code;
		auto glowVertex = glow.vertexSignature(device);
		auto glowPixel = glow.compile(device, ShaderType::PixelShader, "PSMain");
		GraphicsPipelineStateDesc glowDesc{*glowVertex, *glowPixel};
		glowDesc.depthWriteEnabled = false;
		glowDesc.blendMode = BlendMode::Additive;
		glowDesc.cullMode = RasterizerCullMode::None;
		m_glowPipeline = device.createGraphicsPipelineState(glowDesc);
		m_glowBuffer = device.createConstantBuffer({nullptr, sizeof(GlowData)});
		m_instanceBuffer = device.createInstanceBuffer({10000, sizeof(DirectX::XMFLOAT4X4)});

		const ShaderSource sky("Skybox.hlsl");
		auto skyVertex = sky.vertexSignature(device);
		auto skyPixel = sky.compile(device, ShaderType::PixelShader, "PSMain");
		GraphicsPipelineStateDesc skyDesc{*skyVertex, *skyPixel};
		skyDesc.depthWriteEnabled = false;
		skyDesc.depthEqualAllowed = true;
		skyDesc.cullMode = RasterizerCullMode::None;
		m_skybox = std::make_unique<SkyboxRenderer>(device, device.createGraphicsPipelineState(skyDesc));

		// Debug passes test against opaque depth without writing to it.
		const ShaderSource line("Line.hlsl");
		auto lineVertex = line.vertexSignature(device);
		auto linePixel = line.compile(device, ShaderType::PixelShader, "PSMain");
		auto lineGeometry = line.compile(device, ShaderType::GeometryShader, "GSMain");
		GraphicsPipelineStateDesc lineDesc{*lineVertex, *linePixel};
		lineDesc.geometryShader = lineGeometry.get();
		lineDesc.depthWriteEnabled = false;
		lineDesc.cullMode = RasterizerCullMode::None;
		m_linePipeline = device.createGraphicsPipelineState(lineDesc);
		m_lineStyle = device.createConstantBuffer({nullptr, sizeof(DirectX::XMFLOAT4)});

		const ShaderSource sphere("SphereOfInfluence.hlsl");
		auto sphereVertex = sphere.vertexSignature(device);
		auto spherePixel = sphere.compile(device, ShaderType::PixelShader, "PSMain");
		GraphicsPipelineStateDesc sphereDesc{*sphereVertex, *spherePixel};
		sphereDesc.blendMode = BlendMode::AlphaBlend;
		sphereDesc.depthWriteEnabled = false;
		sphereDesc.cullMode = RasterizerCullMode::None;
		m_sphereOfInfluencePipeline = device.createGraphicsPipelineState(sphereDesc);
	}

	void GraphicsEngine::initializeThreading()
	{
		const auto workers = std::thread::hardware_concurrency();
		m_deferredContexts.reserve(workers);
		for (unsigned i = 0; i < workers; ++i)
			m_deferredContexts.push_back(m_graphicsDevice->createDeviceContext());
	}
}
