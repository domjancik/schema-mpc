#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <io.h>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace winrt;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;
using Clock = std::chrono::steady_clock;

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    const auto window = reinterpret_cast<HWND>(std::strtoull(argv[1], nullptr, 10));
    if (!IsWindow(window)) return 3;
    _setmode(_fileno(stdout), _O_BINARY);
    try {
        init_apartment(apartment_type::multi_threaded);
        const auto factory = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        GraphicsCaptureItem item{nullptr};
        check_hresult(factory->CreateForWindow(window, guid_of<GraphicsCaptureItem>(), put_abi(item)));
        const auto size = item.Size();
        if (size.Width < 1280 || size.Height < 925)
            throw std::runtime_error("Use the MPC viewer at 1:1 and show the full screen");
        constexpr int width = 1280, height = 800;
        const UINT x = (size.Width - width) / 2;
        // The 1:1 Akai viewer centers the 800-pixel image between toolbar and status.
        const UINT y = (size.Height - height) / 2 + 39;
        if (y + height > static_cast<UINT>(size.Height))
            throw std::runtime_error("MPC viewer crop does not fit");
        std::fprintf(stderr, "MPC viewer %dx%d, crop %u,%u %dx%d\n", size.Width, size.Height, x, y, width, height);

        com_ptr<ID3D11Device> device;
        com_ptr<ID3D11DeviceContext> context;
        check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
            device.put(), nullptr, context.put()));
        com_ptr<::IInspectable> inspectable;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(), inspectable.put()));
        const auto captureDevice = inspectable.as<IDirect3DDevice>();
        const auto pool = Direct3D11CaptureFramePool::CreateFreeThreaded(
            captureDevice, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size);
        const auto session = pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);
        try { session.IsBorderRequired(false); } catch (const hresult_error&) {}
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        com_ptr<ID3D11Texture2D> staging;
        check_hresult(device->CreateTexture2D(&desc, nullptr, staging.put()));
        const D3D11_BOX crop{x, y, 0, x + width, y + height, 1};
        std::mutex mutex;
        std::vector<unsigned char> latest(width * height * 4), output(latest.size());
        std::atomic<bool> ready{false}, closed{false};
        const auto onClose = item.Closed([&](auto&&, auto&&) { closed = true; });
        const auto onFrame = pool.FrameArrived([&](auto&& source, auto&&) {
            try {
                const auto frame = source.TryGetNextFrame();
                if (!frame) return;
                const auto visible = frame.ContentSize();
                if (visible.Width != size.Width || visible.Height != size.Height) return;
                const auto access = frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
                com_ptr<ID3D11Texture2D> texture;
                check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), texture.put_void()));
                context->CopySubresourceRegion(staging.get(), 0, 0, 0, 0, texture.get(), 0, &crop);
                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (FAILED(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped))) return;
                {
                    const std::scoped_lock lock(mutex);
                    for (int row = 0; row < height; ++row)
                        std::memcpy(latest.data() + row * width * 4,
                                    static_cast<unsigned char*>(mapped.pData) + row * mapped.RowPitch, width * 4);
                    ready = true;
                }
                context->Unmap(staging.get(), 0);
            } catch (const hresult_error&) {
                closed = true;
            }
        });
        session.StartCapture();
        const auto start = Clock::now();
        while (!ready && !closed && Clock::now() - start < std::chrono::seconds(5))
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (!ready) { std::fputs("No frames from the MPC viewer\n", stderr); return 4; }
        while (!closed) {
            const auto frameAt = Clock::now();
            {
                const std::scoped_lock lock(mutex);
                output = latest;
            }
            if (std::fwrite(output.data(), 1, output.size(), stdout) != output.size()) break;
            std::this_thread::sleep_until(frameAt + std::chrono::milliseconds(50));
        }
        session.Close();
        pool.FrameArrived(onFrame);
        pool.Close();
        item.Closed(onClose);
    } catch (const hresult_error& error) {
        std::fprintf(stderr, "Capture error: %s\n", to_string(error.message()).c_str());
        return 5;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Capture error: %s\n", error.what());
        return 5;
    }
}
