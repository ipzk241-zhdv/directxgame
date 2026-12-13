#include <DX3D/Graphics/Core/VertexShaderSignature.h>
#include <DX3D/Graphics/Core/ShaderBinary.h>
#include <DX3D/Graphics/GraphicsUtils.h>
#include <d3dcompiler.h>
#include <string_view>

namespace dx3d
{

	VertexShaderSignature::VertexShaderSignature(const VertexShaderSignatureDesc& desc, const GraphicsResourceDesc& gDesc) :
		GraphicsResource(gDesc), m_vsBinary(desc.vsBinary)
	{
		if (!desc.vsBinary) DX3D_LOG_THROW_ERROR("No shader binary provided.");
		if (desc.vsBinary->getType() != ShaderType::VertexShader) DX3D_LOG_THROW_ERROR("The 'vsBinary' is not a valid vertex shader binary");

		auto vsData = m_vsBinary->getData();
		DX3D_GRAPHICS_LOG_THROW_ON_FAIL(D3DReflect(
			vsData.data,
			vsData.dataSize,
			IID_PPV_ARGS(&m_shaderReflection)
		), "D3DReflect failed.");

		D3D11_SHADER_DESC shaderDesc{};
		DX3D_GRAPHICS_LOG_THROW_ON_FAIL(m_shaderReflection->GetDesc(&shaderDesc), "ID3D11ShaderReflection::GetDesc failed.");

		for (UINT i = 0; i < shaderDesc.InputParameters; ++i)
		{
			D3D11_SIGNATURE_PARAMETER_DESC param{};
			DX3D_GRAPHICS_LOG_THROW_ON_FAIL(m_shaderReflection->GetInputParameterDesc(i, &param),
				"ID3D11ShaderReflection::GetInputParameterDesc failed.");
			// These IDs are supplied by D3D, never by a vertex buffer.
			if (param.SystemValueType == D3D_NAME_VERTEX_ID || param.SystemValueType == D3D_NAME_INSTANCE_ID)
				continue;

			const bool isInstanceData = std::string_view(param.SemanticName) == "TEXCOORD"
				&& param.SemanticIndex >= 4 && param.SemanticIndex <= 7;
			m_elements[m_numElements++] = {
				param.SemanticName,
				param.SemanticIndex,
				getDXGIFormatFromMask(param.ComponentType, param.Mask),
				isInstanceData ? 1u : 0u, // Input Slot: 1 for instances, 0 for vertices
				D3D11_APPEND_ALIGNED_ELEMENT,
				isInstanceData ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA,
				isInstanceData ? 1u : 0u  // InstanceDataStepRate: 1 for instances, 0 for vertices
			};
		}
	}

	BinaryData VertexShaderSignature::getShaderBinaryData() const noexcept
	{
		return m_vsBinary->getData();
	}

	BinaryData VertexShaderSignature::getInputElementsData() const noexcept
	{
		return
		{
			m_elements,
			m_numElements
		};
	}
}
