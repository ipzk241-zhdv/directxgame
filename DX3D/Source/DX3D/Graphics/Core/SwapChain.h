#pragma once
#include <DX3D/Graphics/GraphicsResource.h>

namespace dx3d
{

	class SwapChain final: public GraphicsResource
	{
	public:

		SwapChain(const SwapChainDesc& desc, const GraphicsResourceDesc& gDesc);
		~SwapChain() override;
		SwapChain(const SwapChain&) = delete;
		SwapChain& operator=(const SwapChain&) = delete;
		Rect getSize() const noexcept;
		void waitForFrame(bool directVBlank, bool allowTearing);
		double presentMs() const noexcept { return m_presentMs; }
		bool syncedToOutput() const noexcept { return m_syncedToOutput; }
		void present(bool vsync = false);
		Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_rtv{};
		void resize(int width, int height);

	private:
		void reloadBuffers();
		bool waitForOutput();

	private:
		Microsoft::WRL::ComPtr<IDXGISwapChain> m_swapChain{};
		HANDLE m_frameReady = nullptr;
		Microsoft::WRL::ComPtr<IDXGIOutput> m_output;
		HWND m_window{};
		HMONITOR m_monitor{};
		bool m_syncedToOutput = false;
		bool m_allowTearing = true;
		double m_presentMs = 0;
		Microsoft::WRL::ComPtr<ID3D11DepthStencilView> m_dsv{};
		Rect m_size{};
		friend class DeviceContext;
	};
}

