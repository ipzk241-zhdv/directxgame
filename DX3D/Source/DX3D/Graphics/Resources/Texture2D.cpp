#include <DX3D/Graphics/Resources/Texture2D.h>
#include <wincodec.h>
#include <filesystem>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace dx3d
{
    namespace
    {
        // COM belongs to the calling thread. Leave an existing STA apartment alone.
        class ComScope
        {
        public:
            ComScope() : result(CoInitializeEx(nullptr, COINIT_MULTITHREADED))
            {
                if (result != RPC_E_CHANGED_MODE)
                    DX3D_GRAPHICS_LOG_THROW_ON_FAIL(result, "Failed to initialize COM for texture decoding");
            }
            ~ComScope() { if (SUCCEEDED(result)) CoUninitialize(); }
            ComScope(const ComScope&) = delete;
            ComScope& operator=(const ComScope&) = delete;
        private:
            HRESULT result;
        };

        struct RgbaImage
        {
            UINT width = 0;
            UINT height = 0;
            std::vector<unsigned char> pixels;

            UINT rowPitch() const { return width * 4; }
        };

        RgbaImage decodeImage(const std::string& filePath)
        {
            ComScope apartment;
            ComPtr<IWICImagingFactory> factory;
            DX3D_GRAPHICS_LOG_THROW_ON_FAIL(
                CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)),
                "Failed to create WIC factory");

            ComPtr<IWICBitmapDecoder> decoder;
            DX3D_GRAPHICS_LOG_THROW_ON_FAIL(
                factory->CreateDecoderFromFilename(std::filesystem::path(filePath).c_str(), nullptr,
                    GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder),
                "Failed to open texture: {}", filePath);

            ComPtr<IWICBitmapFrameDecode> frame;
            DX3D_GRAPHICS_LOG_THROW_ON_FAIL(decoder->GetFrame(0, &frame), "Missing image frame: {}", filePath);

            ComPtr<IWICFormatConverter> converter;
            DX3D_GRAPHICS_LOG_THROW_ON_FAIL(factory->CreateFormatConverter(&converter), "Failed to create WIC converter");
            DX3D_GRAPHICS_LOG_THROW_ON_FAIL(
                converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
                    WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom),
                "Failed to convert texture to RGBA: {}", filePath);

            RgbaImage image;
            DX3D_GRAPHICS_LOG_THROW_ON_FAIL(converter->GetSize(&image.width, &image.height),
                "Failed to read texture dimensions: {}", filePath);
            if (!image.width || !image.height || image.width > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
                image.height > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
                DX3D_LOG_THROW_ERROR("Invalid D3D11 texture size {}x{}: {}", image.width, image.height, filePath);

            const UINT bytes = image.rowPitch() * image.height;
            image.pixels.resize(bytes);
            DX3D_GRAPHICS_LOG_THROW_ON_FAIL(
                converter->CopyPixels(nullptr, image.rowPitch(), bytes, image.pixels.data()),
                "Failed to decode texture: {}", filePath);
            return image;
        }
    }

    Texture2D::Texture2D(const std::string& filePath, const GraphicsResourceDesc& gDesc)
        : GraphicsResource(gDesc)
    {
        const auto image = decodeImage(filePath);
        D3D11_TEXTURE2D_DESC texDesc{};
        texDesc.Width = image.width;
        texDesc.Height = image.height;
        texDesc.MipLevels = 0; // Full mip chain for distant and minified surfaces.
        texDesc.ArraySize = 1;
        texDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        texDesc.Usage = D3D11_USAGE_DEFAULT;
        texDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        texDesc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        texDesc.SampleDesc.Count = 1;

        ComPtr<ID3D11Texture2D> texture;
        DX3D_GRAPHICS_LOG_THROW_ON_FAIL(
            m_device.CreateTexture2D(&texDesc, nullptr, &texture),
            "Failed to create Texture2D from file: {}", filePath);

        DX3D_GRAPHICS_LOG_THROW_ON_FAIL(
            m_device.CreateShaderResourceView(texture.Get(), nullptr, &m_srv),
            "Failed to create SRV for texture: {}", filePath);
        // Asset uploads run on the render thread, before recording scene draws.
        ComPtr<ID3D11DeviceContext> immediate;
        m_device.GetImmediateContext(&immediate);
        immediate->UpdateSubresource(texture.Get(), 0, nullptr, image.pixels.data(), image.rowPitch(), 0);
        immediate->GenerateMips(m_srv.Get());
        DX3D_LOG_INFO("Loaded texture '{}' ({}x{})", filePath, image.width, image.height);
    }
}
