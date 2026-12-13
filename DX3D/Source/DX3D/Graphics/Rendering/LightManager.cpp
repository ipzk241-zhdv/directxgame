#include <DX3D/Graphics/Rendering/LightManager.h>
#include <DX3D/Graphics/Core/DeviceContext.h>
#include <DX3D/Graphics/Core/GraphicsDevice.h>
#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace dx3d
{
	static void updateShadowMatrices(Light& light, const XMFLOAT4& position)
	{
		const auto direction = XMLoadFloat3(&light.direction);
		const auto up = std::abs(light.direction.y) > 0.99f
			? XMVectorSet(0, 0, 1, 0) : XMVectorSet(0, 1, 0, 0);

		XMMATRIX view, projection;
		if (light.type == LightType::Directional)
		{
			constexpr float diameter = 200.0f;
			view = XMMatrixLookAtLH(XMVectorScale(direction, -diameter), XMVectorZero(), up);
			projection = XMMatrixOrthographicLH(diameter, diameter, 1.0f, diameter * 4.0f);
		}
		else
		{
			view = XMMatrixLookToLH(XMVectorSetW(XMLoadFloat4(&position), 1.0f), direction, up);
			projection = XMMatrixPerspectiveFovLH(light.spotAngle * 2.0f, 1.0f, 0.1f, light.range);
		}

		auto& shadow = *light.shadow;
		XMStoreFloat4x4(&shadow.view, view);
		XMStoreFloat4x4(&shadow.proj, projection);
		XMStoreFloat4x4(&shadow.viewProj, XMMatrixTranspose(view * projection));
	}

	LightManager::LightManager(std::shared_ptr<GraphicsDevice> device)
		: m_device(std::move(device))
	{
		initShadowArray(m_shadowMapSize, 4);
		InputSystem::get()->addListener(this);
	}

	LightManager::~LightManager()
	{
		InputSystem::get()->removeListener(this);
	}

	void LightManager::clear()
	{
		m_lights.clear();
		m_frameLights.clear();
		m_gpuLights.clear();
		m_shadowCount = 0;
		m_gpuBuffer.reset();
	}

	void LightManager::addLight(Light light, bool shadows)
	{
		// Excess lights still illuminate the scene but cannot sample a missing slice.
		if (shadows && m_shadowCount < m_shadowDSVs.size() && m_lights.size() < MaxLightMatrices)
			light.shadow.emplace().slice = static_cast<int>(m_shadowCount++);
		m_lights.push_back(std::move(light));
	}

	void LightManager::addDirectional(const XMFLOAT3& dir,
		const XMFLOAT3& color,
		float intensity,
		bool shadows, bool fallbackOnly)
	{
		Light light{};
		light.type = LightType::Directional;
		light.fallbackOnly = fallbackOnly;

		XMVECTOR d = XMLoadFloat3(&dir);
		d = XMVector3Normalize(d);
		XMStoreFloat3(&light.direction, d);

		light.color = color;
		light.intensity = intensity;
		addLight(std::move(light), shadows);
	}

	void LightManager::addPoint(const Vec3d& pos,
		const XMFLOAT3& color,
		float range,
		float intensity)
	{
		Light light{};
		light.type = LightType::Point;

		light.position = pos;
		light.color = color;
		light.range = range;
		light.intensity = intensity;

		addLight(std::move(light), false);
	}

	void LightManager::addSpot(const Vec3d& pos,
		const XMFLOAT3& dir,
		float angleDegrees,
		const XMFLOAT3& color,
		float range,
		float intensity,
		bool shadows)
	{
		Light light{};
		light.type = LightType::Spot;

		light.position = pos;

		XMVECTOR d = XMLoadFloat3(&dir);
		d = XMVector3Normalize(d);
		XMStoreFloat3(&light.direction, d);

		light.color = color;
		light.range = range;
		light.intensity = intensity;
		light.spotAngle = XMConvertToRadians(angleDegrees * 0.5f);

		addLight(std::move(light), shadows);
	}

	void LightManager::initShadowArray(UINT size, UINT numSlices)
	{
		m_shadowDSVs.reserve(numSlices);

		D3D11_TEXTURE2D_DESC texDesc = {};
		texDesc.Width = size;
		texDesc.Height = size;
		texDesc.MipLevels = 1;
		texDesc.ArraySize = numSlices;
		texDesc.Format = DXGI_FORMAT_R24G8_TYPELESS;
		texDesc.SampleDesc.Count = 1;
		texDesc.Usage = D3D11_USAGE_DEFAULT;
		texDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;

		ID3D11Device* device = m_device->getD3D11Device();

		// The views retain the texture.
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		HRESULT hr = device->CreateTexture2D(&texDesc, nullptr, &texture);
		DX3D_GRAPHICS_LOG_THROW_ON_FAIL(hr, "Error creating Shadow Texture Array");

		D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
		srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
		srvDesc.Texture2DArray.MostDetailedMip = 0;
		srvDesc.Texture2DArray.MipLevels = 1;
		srvDesc.Texture2DArray.FirstArraySlice = 0;
		srvDesc.Texture2DArray.ArraySize = numSlices;

		hr = device->CreateShaderResourceView(texture.Get(), &srvDesc, m_shadowArraySRV.GetAddressOf());
		DX3D_GRAPHICS_LOG_THROW_ON_FAIL(hr, "Error creating Shadow SRV");

		for (UINT i = 0; i < numSlices; ++i)
		{
			D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
			dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
			dsvDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
			dsvDesc.Texture2DArray.MipSlice = 0;
			dsvDesc.Texture2DArray.FirstArraySlice = i;
			dsvDesc.Texture2DArray.ArraySize = 1;

			Microsoft::WRL::ComPtr<ID3D11DepthStencilView> dsv;
			hr = device->CreateDepthStencilView(texture.Get(), &dsvDesc, dsv.GetAddressOf());
			DX3D_GRAPHICS_LOG_THROW_ON_FAIL(hr, "Error creating Shadow DSV Slice");

			m_shadowDSVs.push_back(std::move(dsv));
		}
	}

	void LightManager::prepareFrame(DeviceContext& context, const Vec3d& cameraPosition, std::span<const StarLight> stars)
	{
		m_frameLights.clear();
		for (const auto& light : m_lights)
			if (!light.fallbackOnly || stars.empty()) m_frameLights.push_back(light);

		m_gpuLights.clear();
		for (auto& light : m_frameLights)
		{
			const auto relative = light.position - cameraPosition;
			LightGPU gpu{};
			gpu.type = static_cast<int>(light.type);
			gpu.posRange = { static_cast<float>(relative.x), static_cast<float>(relative.y),
				static_cast<float>(relative.z), light.range };
			gpu.dirSpot = { light.direction.x, light.direction.y, light.direction.z, light.spotAngle };
			gpu.colInt = { light.color.x, light.color.y, light.color.z, light.intensity };
			gpu.shadowMapIndex = light.shadow ? light.shadow->slice : -1;
			if (light.shadow)
				updateShadowMatrices(light, gpu.posRange);
			m_gpuLights.push_back(gpu);
		}

		// Append stars after the shadow-capable lights to preserve matrix indices.
		for (const auto& star : stars)
		{
			const auto& p = star.cameraRelativePosition;
			const auto& c = star.tint;
			LightGPU gpu{};
			gpu.type = static_cast<int>(LightType::Star);
			gpu.posRange = {p.x, p.y, p.z, star.settings.halfDistance};
			gpu.colInt = {c.x, c.y, c.z, star.settings.intensity};
			gpu.shadowMapIndex = -1;
			m_gpuLights.push_back(gpu);
		}
		if (m_gpuLights.empty()) return;
		if (!m_gpuBuffer || m_gpuBuffer->getCount() != m_gpuLights.size())
			m_gpuBuffer = m_device->createStructuredBuffer(m_gpuLights);
		else
			m_gpuBuffer->update(*context.getD3D11Context(), m_gpuLights);
	}

	void LightManager::onKeyUp(int key)
	{
		const float step = XMConvertToRadians(0.5f);
		for (auto& light : m_lights)
		{
			if (light.type == LightType::Spot && (key == 'N' || key == 'M'))
				light.spotAngle = std::clamp(light.spotAngle + (key == 'N' ? step : -step),
					step, XM_PIDIV2 - step);
			if (key == 'Y') light.position.y += 1.0;
			if (key == 'H') light.position.y -= 1.0;
		}
	}

	void LightManager::bind(DeviceContext& context, unsigned slot)
	{
		if (!m_gpuBuffer) return;
		context.setStructuredBuffer(*m_gpuBuffer, slot);
	}
}
