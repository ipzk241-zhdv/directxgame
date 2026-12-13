#include <DX3D/Graphics/Rendering/RenderSystem.h>
#include <DX3D/Core/Time.h>
#include <DX3D/Graphics/Resources/Texture2D.h>
#include <DX3D/Graphics/Buffers/StructuredBuffer.h>
#include <DX3D/Graphics/Buffers/InstanceBuffer.h>
#include <DX3D/Math/Frustrum.h>
#include <DirectXMath.h>
#include <cstring>
#include <unordered_map>

namespace dx3d
{
	using namespace DirectX;

	namespace
	{
		constexpr size_t MaxLights = LightManager::MaxLightMatrices;

		// Imported models use either separate meshes or ranges in one index buffer.
		template<typename Draw>
		void forEachMeshRange(DeviceContext& context, const ModelGPU& model, Draw draw)
		{
			if (!model.submeshes.empty())
			{
				for (const auto& part : model.submeshes)
				{
					if (!part.mesh) continue;
					context.setVertexBuffer(part.mesh->getVertexBuffer());
					context.setIndexBuffer(part.mesh->getIndexBuffer());
					draw(part.materialIndex, part.mesh->getIndexBuffer().getIndexCount(), 0u);
				}
				return;
			}

			if (!model.mesh) return;
			context.setVertexBuffer(model.mesh->getVertexBuffer());
			context.setIndexBuffer(model.mesh->getIndexBuffer());
			for (const auto& group : model.materialGroups)
				draw(group.materialIndex, group.indexCount, group.startIndex);
		}

		void bindMaterial(DeviceContext& context, const ConstantBuffer& buffer, const ModelGPU& model, int index, const Material* materialOverride)
		{
			MaterialDataGPU data{};
			data.albedo = { 1.0f, 1.0f, 1.0f };
			data.roughness = 0.5f;
			ID3D11ShaderResourceView* texture = nullptr;
			ID3D11ShaderResourceView* roughnessMap = nullptr;

			data.useOverride = materialOverride != nullptr;
			if (materialOverride || (index >= 0 && static_cast<size_t>(index) < model.materials.size()))
			{
				const auto& material = materialOverride ? *materialOverride : model.materials[index];
				data.albedo = material.diffuseColor;
				data.roughness = material.roughness;
				data.metallic = material.metallic;
				data.emission = material.emission;
				data.unlit = material.unlit;
				data.smoothSphere = material.smoothSphere;
				data.atmosphereColor = material.atmosphereColor;
				data.atmosphere = material.smoothSphere ? material.atmosphere : 0.0f;
				if (material.star) data.surfaceTime = static_cast<float>(Time::Instance()->unscaledTotalTime());
				if (material.diffuseTexture)
					texture = material.diffuseTexture->getSRV();
				if (material.roughnessTexture)
					roughnessMap = material.roughnessTexture->getSRV();
			}

			data.hasTexture = texture != nullptr;
			data.hasRoughnessMap = roughnessMap != nullptr;
			context.updateConstantBuffer(buffer, &data, sizeof(data));
			context.setPSConstantBuffer(buffer, 3);
			context.setPSTexture(texture, 0);
			context.setPSTexture(roughnessMap, 3);
		}

		void uploadInstances(DeviceContext& context, InstanceBuffer& buffer, const XMFLOAT4X4* matrices, unsigned count)
		{
			buffer.resize(count);
			auto mapped = context.mapBuffer(buffer.getBuffer());
			std::memcpy(mapped.pData, matrices, count * sizeof(XMFLOAT4X4));
			context.unmapBuffer(buffer.getBuffer());
		}

		void clearInstanceSlot(DeviceContext& context)
		{
			ID3D11Buffer* empty = nullptr;
			UINT zero = 0;
			context.getD3D11Context()->IASetVertexBuffers(1, 1, &empty, &zero, &zero);
		}
	}

	struct CameraData
	{
		XMFLOAT3 cameraPos;
		float    ambientIntensity;
		int      lightCount;
		int      mipMode;
		XMFLOAT2 _padding; // 16-byte alignment
	};

	RenderSystem::RenderSystem(std::shared_ptr<GraphicsDevice> device,
		DeviceContextPtr context)
		: m_device(std::move(device)), m_context(std::move(context))
	{

		m_instancedDepthVS = m_device->createVertexShaderFromFile("DX3D/Assets/Shaders/ShadowDepthInstancedVS.hlsl", "VSMain");
		m_cameraBuffer = m_device->createConstantBuffer({ nullptr, sizeof(CameraData) });
		m_instancedTransformCB = m_device->createConstantBuffer({ nullptr, sizeof(TransformData) });
		m_singleDrawTransformCB = m_device->createConstantBuffer({ nullptr, sizeof(TransformData) });
		m_lightManager = std::make_unique<LightManager>(m_device);

		m_materialBuffer = m_device->createConstantBuffer({ nullptr, sizeof(MaterialDataGPU) });

		m_depthCB = m_device->createConstantBuffer({ nullptr, sizeof(XMFLOAT4X4) });
		m_depthVS = m_device->createVertexShaderFromFile("DX3D/Assets/Shaders/ShadowDepthVS.hlsl", "VSMain");
		m_lightMatrixBuffer = m_device->createConstantBuffer(
			{ nullptr, sizeof(XMFLOAT4X4) * MaxLights });

		m_psSampler = m_device->createSampler();
		m_planetSampler = m_device->createSampler(true);
		m_shadowSampler = m_device->createShadowSampler();

		D3D11_RASTERIZER_DESC shadowRS = {};
		shadowRS.CullMode = D3D11_CULL_BACK;
		shadowRS.FillMode = D3D11_FILL_SOLID;
		shadowRS.DepthClipEnable = TRUE;

		DX3D_GRAPHICS_LOG_THROW_ON_FAIL(
			m_device->getD3D11Device()->CreateRasterizerState(&shadowRS, &m_shadowRasterizer),
			"Failed to create shadow rasterizer");
	}

	void RenderSystem::setPipeline(GraphicsPipelineStatePtr pipeline) noexcept
	{
		m_pipeline = std::move(pipeline);
	}

	void RenderSystem::setInstancedPipeline(GraphicsPipelineStatePtr pipeline) noexcept
	{
		m_instancedPipeline = std::move(pipeline);
	}

	void RenderSystem::setStarPipelines(GraphicsPipelineStatePtr single, GraphicsPipelineStatePtr instanced)
	{
		m_starPipeline = std::move(single);
		m_instancedStarPipeline = std::move(instanced);
	}

	void RenderSystem::beginModelPass(DeviceContext& context)
	{
		if (m_pipeline)
			context.setGraphicsPipelineState(*m_pipeline);
		setFrameResources(context);
	}

	void RenderSystem::setFrameResources(DeviceContext& context)
	{
		// Bind Camera (Slot 1)
		context.setVSConstantBuffer(*m_cameraBuffer, 1);
		context.setPSConstantBuffer(*m_cameraBuffer, 1);

		// Bind Lights (Slot 2)
		context.setVSConstantBuffer(*m_lightMatrixBuffer, 2);
		context.setPSConstantBuffer(*m_lightMatrixBuffer, 2);

		// Basic.hlsl: diffuse texture at s0, shadow comparison at s1.
		context.setPSSampler(m_psSampler.Get(), 0);
		context.setPSSampler(m_shadowSampler.Get(), 1);
		context.setPSSampler(m_planetSampler.Get(), 2);
		context.setPSTexture(m_lightManager->getShadowSRV(), 2);
		m_lightManager->bind(context, 1);
	}

	void RenderSystem::beginFrame(SwapChain& swapChain, const XMFLOAT4& clearColor)
	{
		m_context->clearAndSetBackBuffer(swapChain, clearColor);

		m_context->setViewportSize(swapChain.getSize());

		const auto& lights = m_lightManager->getFrameLights();
		XMFLOAT4X4 lightMatrices[MaxLights];
		for (auto& matrix : lightMatrices)
			XMStoreFloat4x4(&matrix, XMMatrixIdentity());

		for (size_t i = 0; i < lights.size() && i < MaxLights; ++i)
		{
			if (lights[i].shadow)
				lightMatrices[i] = lights[i].shadow->viewProj;
		}
		m_context->updateConstantBuffer(*m_lightMatrixBuffer, lightMatrices, sizeof(lightMatrices));

		// Positions are camera-relative: the camera stays at the origin.
		CameraData cam{};
		cam.ambientIntensity = 0.25f;
		cam.lightCount = m_lightManager->gpuLightCount();
		cam.mipMode = static_cast<int>(mipMode);
		m_context->updateConstantBuffer(*m_cameraBuffer, &cam, sizeof(cam));
		beginModelPass(*m_context);
	}

	void RenderSystem::renderShadows(InstanceBuffer& instanceBuffer, const Camera& camera, std::span<const StarLight> stars)
	{
		// Both passes must use the same camera-relative light transforms.
		m_lightManager->prepareFrame(*m_context, camera.renderSpace(), stars);
		m_context->m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		m_context->m_context->RSSetState(m_shadowRasterizer.Get());

		ID3D11Buffer* nullBuf = nullptr;
		ID3D11ShaderResourceView* nullSRV = nullptr;

		for (UINT slot = 0; slot < 8; ++slot) {
			auto ctx = m_context->m_context;
			ctx->VSSetConstantBuffers(slot, 1, &nullBuf);
			ctx->PSSetConstantBuffers(slot, 1, &nullBuf);
		}
		m_context->m_context->PSSetShaderResources(2, 1, &nullSRV);

		Rect viewport{};
		viewport.width = viewport.height = static_cast<int>(m_lightManager->getShadowMapSize());
		m_context->setViewportSize(viewport);

		for (const auto& light : m_lightManager->getFrameLights())
		{
			if (light.shadow)
				renderSingleLightShadows(*light.shadow, instanceBuffer);
		}

		if (m_pipeline) m_context->setGraphicsPipelineState(*m_pipeline);
		else m_context->m_context->RSSetState(nullptr);

		m_context->setDepthTarget(nullptr);
		m_context->setPSConstantBuffer(*m_lightMatrixBuffer, 2);
		m_context->setVSConstantBuffer(*m_lightMatrixBuffer, 2);
	}

	void RenderSystem::renderSingleLightShadows(const LightShadowData& shadow, InstanceBuffer& instanceBuffer)
	{
		ID3D11DepthStencilView* dsv = m_lightManager->getShadowDSV(shadow.slice);
		if (!dsv) return;

		m_context->setDepthTargetArraySlice(dsv);
		m_context->clearDepth(*dsv);

		XMMATRIX V = XMLoadFloat4x4(&shadow.view);
		XMMATRIX P = XMLoadFloat4x4(&shadow.proj);
		XMMATRIX VP = V * P;

		Frustum lightFrustum{};
		lightFrustum.constructFromViewProj(shadow.view, shadow.proj);

		std::unordered_map<ModelGPU*, std::vector<DirectX::XMFLOAT4X4>> lightBatchesMap;

		for (const auto& proxy : m_shadowProxies)
		{
			AABB worldBounds = proxy.bounds;

			if (lightFrustum.checkAABB(worldBounds))
			{
				lightBatchesMap[proxy.model].push_back(proxy.world);
			}
		}

		for (const auto& [model, matrices] : lightBatchesMap)
		{
			const bool instanced = matrices.size() > 1;
			const auto& pipeline = instanced ? m_instancedPipeline : m_pipeline;
			if (pipeline) m_context->setGraphicsPipelineState(*pipeline);
			// Light projections and shadow samplers use conventional Z. Restore
			// D3D11's default LESS + depth writes after binding the camera pipeline.
			m_context->m_context->OMSetDepthStencilState(nullptr, 0);
			m_context->setVertexShader(instanced ? m_instancedDepthVS.Get() : m_depthVS.Get());
			m_context->setPixelShader(nullptr);

			if (!instanced)
			{

				XMMATRIX W = XMLoadFloat4x4(&matrices[0]);
				XMFLOAT4X4 cb;
				XMStoreFloat4x4(&cb, XMMatrixTranspose(W * VP));

				m_context->updateConstantBuffer(*m_depthCB, &cb, sizeof(cb));
				m_context->setVSConstantBuffer(*m_depthCB, 0);

				if (model->mesh)
				{
					m_context->setVertexBuffer(model->mesh->getVertexBuffer());
					m_context->setIndexBuffer(model->mesh->getIndexBuffer());
					m_context->drawIndexedTriangleList(model->mesh->getIndexBuffer().getIndexCount(), 0, 0);
				}
				else
				{
					forEachMeshRange(*m_context, *model, [&](int, unsigned count, unsigned first)
					{
						m_context->drawIndexedTriangleList(count, first, 0);
					});
				}
			}
			else
			{
				XMFLOAT4X4 vpFloat4x4;
				XMStoreFloat4x4(&vpFloat4x4, XMMatrixTranspose(VP));
				m_context->updateConstantBuffer(*m_depthCB, &vpFloat4x4, sizeof(vpFloat4x4));
				m_context->setVSConstantBuffer(*m_depthCB, 0);

				const auto instanceCount = static_cast<unsigned>(matrices.size());
				uploadInstances(*m_context, instanceBuffer, matrices.data(), instanceCount);
				m_context->setInstanceBuffer(instanceBuffer, 1);
				forEachMeshRange(*m_context, *model, [&](int, unsigned count, unsigned first)
				{
					m_context->drawIndexedInstanced(count, instanceCount, first, 0, 0);
				});
			}
		}

		clearInstanceSlot(*m_context);
	}

	void RenderSystem::drawModel(
		DeviceContext& context,
		const ModelGPU& model,
		const ConstantBuffer& objectCB,
		const XMFLOAT4X4& world, const Material* materialOverride)
	{
		TransformData cbData{};

		XMMATRIX W = XMLoadFloat4x4(&world);
		XMStoreFloat4x4(&cbData.world, XMMatrixTranspose(W));

		cbData.view = m_viewGPU;
		cbData.projection = m_projGPU;

		context.updateConstantBuffer(objectCB, &cbData, sizeof(cbData));
		context.setVSConstantBuffer(objectCB, 0);
		const bool star = materialOverride && materialOverride->star;
		if (star) context.setGraphicsPipelineState(*m_starPipeline);

		forEachMeshRange(context, model, [&](int material, unsigned count, unsigned first)
		{
			bindMaterial(context, *m_materialBuffer, model, material, materialOverride);
			context.drawIndexedTriangleList(count, first, 0);
		});
		if (star) context.setGraphicsPipelineState(*m_pipeline);
	}

	void RenderSystem::setCameraMatrices(const XMFLOAT4X4& view, const XMFLOAT4X4& proj)
	{
		XMMATRIX V = XMLoadFloat4x4(&view);
		XMMATRIX P = XMLoadFloat4x4(&proj);

		// Transpose once and store
		XMStoreFloat4x4(&m_viewGPU, XMMatrixTranspose(V));
		XMStoreFloat4x4(&m_projGPU, XMMatrixTranspose(P));
	}


	void RenderSystem::buildBatches(const std::vector<RenderProxy>& visibleProxies, const std::vector<RenderProxy>& shadowProxies)
	{
		m_singleDrawObjects.clear();
		m_instancedDraws.clear();
		m_instancedTransforms.clear();
		m_shadowProxies = shadowProxies;

		struct BatchKey
		{
			ModelGPU* model;
			const Material* material;
			bool operator==(const BatchKey&) const = default;
		};
		struct BatchHash
		{
			size_t operator()(BatchKey key) const noexcept
			{
				return std::hash<ModelGPU*>{}(key.model) ^ (std::hash<const Material*>{}(key.material) << 1);
			}
		};
		std::unordered_map<BatchKey, std::vector<XMFLOAT4X4>, BatchHash> modelGroups;

		for (const auto& proxy : visibleProxies)
		{
			if (!proxy.model) continue;
			modelGroups[{proxy.model, proxy.materialOverride}].push_back(proxy.world);
		}

		for (auto& [key, worldMatrices] : modelGroups)
		{
			if (worldMatrices.size() == 1)
			{
				SingleDrawItem item{};
				item.model = key.model;
				item.materialOverride = key.material;
				item.objectCB = m_singleDrawTransformCB.get();
				item.worldMatrix = worldMatrices[0];
				m_singleDrawObjects.push_back(item);
			}
			else if (worldMatrices.size() > 1)
			{
				InstancedDrawItem batch;
				batch.model = key.model;
				batch.materialOverride = key.material;
				batch.transformStartIndex = static_cast<uint32_t>(m_instancedTransforms.size());
				batch.instanceCount = static_cast<uint32_t>(worldMatrices.size());

				m_instancedTransforms.insert(m_instancedTransforms.end(), worldMatrices.begin(), worldMatrices.end());

				m_instancedDraws.push_back(batch);
			}
		}
	}

	void RenderSystem::drawInstancedBatches(DeviceContext& context, InstanceBuffer& instanceBuffer)
	{
		if (m_instancedDraws.empty()) return;

		context.setGraphicsPipelineState(*m_instancedPipeline);
		context.getD3D11Context()->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		setFrameResources(context);

		TransformData cbData{};
		XMStoreFloat4x4(&cbData.world, XMMatrixIdentity());
		cbData.view = m_viewGPU;
		cbData.projection = m_projGPU;

		context.updateConstantBuffer(*m_instancedTransformCB, &cbData, sizeof(cbData));
		context.setVSConstantBuffer(*m_instancedTransformCB, 0);

		for (const auto& batch : m_instancedDraws)
		{
			uploadInstances(context, instanceBuffer, &m_instancedTransforms[batch.transformStartIndex], batch.instanceCount);
			drawModelInstanced(context, *batch.model, instanceBuffer, batch.instanceCount, batch.materialOverride);
		}
	}

	void RenderSystem::drawModelInstanced(
		DeviceContext& context,
		const ModelGPU& model,
		const InstanceBuffer& instanceBuffer,
		unsigned int instanceCount, const Material* materialOverride)
	{
		context.setInstanceBuffer(instanceBuffer, 1);

		const bool star = materialOverride && materialOverride->star;
		if (star) context.setGraphicsPipelineState(*m_instancedStarPipeline);
		forEachMeshRange(context, model, [&](int material, unsigned count, unsigned first)
		{
			bindMaterial(context, *m_materialBuffer, model, material, materialOverride);
			context.drawIndexedInstanced(count, instanceCount, first, 0, 0);
		});
		if (star) context.setGraphicsPipelineState(*m_instancedPipeline);
		clearInstanceSlot(context);
	}
}
