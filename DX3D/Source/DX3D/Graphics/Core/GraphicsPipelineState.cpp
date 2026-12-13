#include <DX3D/Graphics/Core/GraphicsPipelineState.h>
#include <DX3D/Graphics/Core/ShaderBinary.h>
#include <DX3D/Graphics/Core/VertexShaderSignature.h>

namespace dx3d
{

	dx3d::GraphicsPipelineState::GraphicsPipelineState(const GraphicsPipelineStateDesc& desc, const GraphicsResourceDesc& gDesc) :
		GraphicsResource(gDesc)
	{
		if (desc.ps.getType() != ShaderType::PixelShader)
			DX3D_LOG_THROW_ERROR("The 'ps' member is not a valid pixel shader binary.");

		auto vs = desc.vs.getShaderBinaryData();
		auto ps = desc.ps.getData();
		auto vsInputElements = desc.vs.getInputElementsData();


		if (vsInputElements.dataSize)
		{
			DX3D_GRAPHICS_LOG_THROW_ON_FAIL(m_device.CreateInputLayout(
				static_cast<const D3D11_INPUT_ELEMENT_DESC*>(vsInputElements.data),
				static_cast<unsigned int>(vsInputElements.dataSize),
				vs.data, vs.dataSize, &m_layout), "CreateInputLayout failed.");
		}

		DX3D_GRAPHICS_LOG_THROW_ON_FAIL(m_device.CreateVertexShader(vs.data, vs.dataSize, nullptr, &m_vs), "CreateVertexShader failed.");
		DX3D_GRAPHICS_LOG_THROW_ON_FAIL(m_device.CreatePixelShader(ps.data, ps.dataSize, nullptr, &m_ps), "CreatePixelShader failed.");
		if(desc.geometryShader) {
			if(desc.geometryShader->getType()!=ShaderType::GeometryShader) DX3D_LOG_THROW_ERROR("Invalid geometry shader binary.");
			const auto gs=desc.geometryShader->getData();
			DX3D_GRAPHICS_LOG_THROW_ON_FAIL(m_device.CreateGeometryShader(gs.data,gs.dataSize,nullptr,&m_gs),"CreateGeometryShader failed.");
		}

		D3D11_DEPTH_STENCIL_DESC dsDesc{};
		dsDesc.DepthEnable = TRUE;
		dsDesc.DepthWriteMask = desc.depthWriteEnabled
			? D3D11_DEPTH_WRITE_MASK_ALL
			: D3D11_DEPTH_WRITE_MASK_ZERO;
		dsDesc.DepthFunc = desc.depthEqualAllowed ? D3D11_COMPARISON_GREATER_EQUAL : D3D11_COMPARISON_GREATER;
		dsDesc.StencilEnable = FALSE;
		DX3D_GRAPHICS_LOG_THROW_ON_FAIL(m_device.CreateDepthStencilState(&dsDesc, &m_depthStencilState), "CreateDepthStencilState failed.");

		D3D11_BLEND_DESC blendDesc{};
		blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
		if (desc.blendMode == BlendMode::Additive)
		{
			auto& target = blendDesc.RenderTarget[0];
			target.BlendEnable = TRUE;
			target.SrcBlend = target.DestBlend = D3D11_BLEND_ONE;
			target.BlendOp = D3D11_BLEND_OP_ADD;
			target.SrcBlendAlpha = D3D11_BLEND_ZERO;
			target.DestBlendAlpha = D3D11_BLEND_ONE;
			target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
		}
		else if (desc.blendMode == BlendMode::AlphaBlend)
		{
			blendDesc.RenderTarget[0].BlendEnable = TRUE;
			blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
			blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
			blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
			blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
			blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
			blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
		}
		else
		{
			blendDesc.RenderTarget[0].BlendEnable = FALSE;
			blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
			blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
			blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
			blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
			blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
			blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
		}
		DX3D_GRAPHICS_LOG_THROW_ON_FAIL(m_device.CreateBlendState(&blendDesc, &m_blendState), "CreateBlendState failed.");

		D3D11_RASTERIZER_DESC rsDesc = {};
		rsDesc.CullMode = desc.cullMode == RasterizerCullMode::None
			? D3D11_CULL_NONE
			: D3D11_CULL_BACK;
		rsDesc.FillMode = D3D11_FILL_SOLID;  // Render triangles
		rsDesc.FrontCounterClockwise = FALSE;
		rsDesc.DepthClipEnable = TRUE;
		rsDesc.MultisampleEnable = FALSE;
		rsDesc.AntialiasedLineEnable = FALSE;

		// Default bias for normal rendering is 0
		rsDesc.DepthBias = 0;
		rsDesc.SlopeScaledDepthBias = 0.0f;
		rsDesc.DepthBiasClamp = 0.0f;

		DX3D_GRAPHICS_LOG_THROW_ON_FAIL(m_device.CreateRasterizerState(&rsDesc, &m_rasterizerState), "CreateRasterizerState failed.");
	}
}
