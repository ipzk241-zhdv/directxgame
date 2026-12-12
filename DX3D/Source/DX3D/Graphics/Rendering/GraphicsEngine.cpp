#include <DX3D/Graphics/Rendering/GraphicsEngine.h>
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

using namespace DirectX;

namespace dx3d
{
	namespace
	{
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

		compileShaders();
		initializeThreading();

		m_renderSystem = std::make_unique<RenderSystem>(m_graphicsDevice, m_deviceContext);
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
			m_deviceContext->getD3D11Context());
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
		m_renderSystem->renderShadows(*m_instanceBuffer, camera);

		m_renderSystem->beginFrame(swapChain, { 0.2f, 0.2f, 0.2f, 1.0f });

		executeSingleDraws(swapChain);
		executeInstancedDraws(swapChain);

		// Debug geometry is rendered after opaque scene geometry. This lets
		// transparent debug volumes blend over distant objects while the depth
		// buffer still hides portions behind nearer opaque surfaces.
		if (onDrawDebug) {
			beginLineDebugPass(*m_deviceContext);
			onDrawDebug(*m_deviceContext, view, proj);
		}

		ImGui::Render();
		ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

		m_renderSystem->endFrame(*m_graphicsDevice, swapChain, vsync);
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
				m_renderSystem->drawModel(context, *item.model, *item.objectCB, item.worldMatrix);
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
		const ShaderSource basic("Basic.hlsl");
		auto vertex = basic.vertexSignature(device);
		auto pixel = basic.compile(device, ShaderType::PixelShader, "PSMain");
		m_pipeline = device.createGraphicsPipelineState({*vertex, *pixel});
		auto instanced = ShaderSource("BasicInstancedVS.hlsl").vertexSignature(device);
		m_instancedPipeline = device.createGraphicsPipelineState({*instanced, *pixel});
		m_instanceBuffer = device.createInstanceBuffer({10000, sizeof(DirectX::XMFLOAT4X4)});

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
