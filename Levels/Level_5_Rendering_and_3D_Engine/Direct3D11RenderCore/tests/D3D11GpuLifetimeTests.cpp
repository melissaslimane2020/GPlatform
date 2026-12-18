#include "GPlatform/Renderer/D3D11GpuLifetime.hpp"
#include "GPlatform/Renderer/D3D11RenderCore.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <cassert>
#include <array>
#include <iterator>
#include <memory>
#include <utility>
#include <mutex>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace GPlatform::Renderer;

namespace
{
    void TestSubmissionOrderingAndRenderThread()
    {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        D3D_FEATURE_LEVEL selected{};
        constexpr D3D_FEATURE_LEVEL levels[]{D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
            D3D_FEATURE_LEVEL_10_0};
        const HRESULT created = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, static_cast<UINT>(std::size(levels)),
            D3D11_SDK_VERSION, &device, &selected, &context);
        assert(SUCCEEDED(created));

        D3D11GpuLifetime queue;
        assert(queue.Initialize(device.Get(), context.Get()));
        const auto renderThread = std::this_thread::get_id();
        std::mutex mutex;
        std::vector<int> order;
        std::thread producer([&]
        {
            assert(queue.Enqueue([&](ID3D11Device*, ID3D11DeviceContext*)
            {
                assert(std::this_thread::get_id() == renderThread);
                std::lock_guard lock(mutex);
                order.push_back(1);
            }));
            assert(queue.Enqueue([&](ID3D11Device*, ID3D11DeviceContext*)
            {
                assert(std::this_thread::get_id() == renderThread);
                std::lock_guard lock(mutex);
                order.push_back(2);
            }));
            assert(!queue.Process());
        });
        producer.join();
        assert(queue.PendingWorkCount() == 2);
        assert(queue.Process());
        assert((order == std::vector<int>{1, 2}));
        assert(queue.WaitIdle(5000));
        queue.Shutdown();
    }

    void TestDeferredComReleaseWaitsForEventQuery()
    {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        D3D_FEATURE_LEVEL selected{};
        constexpr D3D_FEATURE_LEVEL levels[]{D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
            D3D_FEATURE_LEVEL_10_0};
        assert(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, static_cast<UINT>(std::size(levels)),
            D3D11_SDK_VERSION, &device, &selected, &context)));

        D3D11GpuLifetime queue;
        assert(queue.Initialize(device.Get(), context.Get()));
        D3D11_BUFFER_DESC description{};
        description.ByteWidth = 256;
        description.Usage = D3D11_USAGE_DEFAULT;
        description.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        ComPtr<ID3D11Buffer> buffer;
        assert(SUCCEEDED(device->CreateBuffer(&description, nullptr, &buffer)));
        bool cpuDestroyed = false;
        auto cpuPayload = std::shared_ptr<std::array<std::uint32_t, 64>>(
            new std::array<std::uint32_t, 64>(), [&](std::array<std::uint32_t, 64>* value)
            {
                cpuDestroyed = true;
                delete value;
            });
        cpuPayload->fill(42);
        // This update is submitted to the immediate context before the retirement fence.
        context->UpdateSubresource(buffer.Get(), 0, nullptr, cpuPayload->data(), 0, 0);
        ComPtr<IUnknown> retained;
        assert(SUCCEEDED(buffer.As(&retained)));
        buffer.Reset();
        assert(queue.Retire(std::move(retained)));
        std::shared_ptr<void> trackedCpuPayload = cpuPayload;
        cpuPayload.reset();
        assert(queue.Retire(std::move(trackedCpuPayload)));
        assert(!cpuDestroyed);
        assert(queue.RetainedResourceCount() == 2);

        // Processing places D3D11_QUERY_EVENT after all previously submitted work.
        assert(queue.Process());
        if (queue.InFlightBatchCount() != 0)
            assert(queue.RetainedResourceCount() == 2);
        assert(queue.WaitIdle(5000));
        assert(cpuDestroyed);
        assert(queue.RetainedResourceCount() == 0);
        queue.Shutdown();
    }

    void TestShutdownDrainsPendingCpuRetirement()
    {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        D3D_FEATURE_LEVEL selected{};
        constexpr D3D_FEATURE_LEVEL levels[]{D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
            D3D_FEATURE_LEVEL_10_0};
        assert(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, static_cast<UINT>(std::size(levels)),
            D3D11_SDK_VERSION, &device, &selected, &context)));

        D3D11GpuLifetime queue;
        assert(queue.Initialize(device.Get(), context.Get()));
        bool destroyed = false;
        auto payload = std::shared_ptr<int>(new int(7), [&](int* value)
        {
            destroyed = true;
            delete value;
        });
        assert(queue.Retire(std::static_pointer_cast<void>(payload)));
        payload.reset();
        assert(!destroyed);
        queue.Shutdown();
        assert(destroyed);
    }

    void TestResizeAndRepeatedTargetRecreation()
    {
        constexpr wchar_t className[] = L"GPlatformD3D11ResizeTestWindow";
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = className;
        const ATOM atom = RegisterClassW(&windowClass);
        assert(atom != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS);
        HWND window = CreateWindowExW(0, className, L"GPlatform D3D11 resize test",
            WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr,
            GetModuleHandleW(nullptr), nullptr);
        assert(window != nullptr);

        D3D11RenderCore core;
        assert(core.Initialize(window, 64, 64));
        const auto capabilities = core.QueryCapabilities();
        assert(capabilities.deviceReady);
        // Output and format capabilities are reported independently; WARP is not required to expose HDR10.
        assert(capabilities.hdrSwapChainPresentation == false || capabilities.hdrMonitor);
        const float clearColor[]{0.08f, 0.12f, 0.2f, 1.0f};
        constexpr std::array<std::array<UINT, 2>, 8> sizes{{
            {{96, 48}}, {{320, 180}}, {{128, 128}}, {{640, 360}},
            {{64, 64}}, {{192, 108}}, {{800, 600}}, {{64, 64}}
        }};

        for (const auto& size : sizes)
        {
            assert(core.Resize(size[0], size[1]));
            assert(core.IsReady());
            assert(core.RenderTarget() != nullptr);
            assert(core.DepthTarget() != nullptr);
            assert(core.BeginFrame(clearColor));
            core.Present(false);
            assert(core.IsReady());
        }

        assert(!core.Resize(0, 0));
        assert(core.IsReady());
        assert(core.Resize(64, 64));
        assert(core.IsReady());

        core.Shutdown();
        DestroyWindow(window);
        UnregisterClassW(className, GetModuleHandleW(nullptr));
    }

    void TestShutdownReinitializeRestoresRegisteredResources()
    {
        constexpr wchar_t className[] = L"GPlatformD3D11ReinitializeTestWindow";
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = className;
        const ATOM atom = RegisterClassW(&windowClass);
        assert(atom != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS);
        HWND window = CreateWindowExW(0, className, L"GPlatform D3D11 reinitialize test",
            WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr,
            GetModuleHandleW(nullptr), nullptr);
        assert(window != nullptr);

        D3D11RenderCore core;
        int lostCalls = 0;
        int restoredCalls = 0;
        ComPtr<ID3D11Buffer> resource;
        const auto token = core.RegisterDeviceResourceCallbacks(
            [&] { ++lostCalls; resource.Reset(); },
            [&](ID3D11Device* device, std::uint64_t)
            {
                assert(device != nullptr);
                D3D11_BUFFER_DESC description{};
                description.ByteWidth = 128;
                description.Usage = D3D11_USAGE_DEFAULT;
                description.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                assert(SUCCEEDED(device->CreateBuffer(&description, nullptr, &resource)));
                ++restoredCalls;
                return true;
            });
        assert(token != 0);
        assert(core.Initialize(window, 64, 64));
        assert(restoredCalls == 1 && resource != nullptr);
        core.Shutdown();
        assert(lostCalls == 1 && resource == nullptr);

        assert(core.Initialize(window, 96, 64));
        assert(restoredCalls == 2 && resource != nullptr);
        core.Shutdown();
        assert(lostCalls == 2 && resource == nullptr);
        core.UnregisterDeviceResourceCallbacks(token);
        DestroyWindow(window);
        UnregisterClassW(className, GetModuleHandleW(nullptr));
    }

    void TestDeviceLossAndResourceRecreation()
    {
        constexpr wchar_t className[] = L"GPlatformD3D11LifetimeTestWindow";
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = className;
        const ATOM atom = RegisterClassW(&windowClass);
        assert(atom != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS);
        HWND window = CreateWindowExW(0, className, L"GPlatform D3D11 test",
            WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr,
            GetModuleHandleW(nullptr), nullptr);
        assert(window != nullptr);

        D3D11RenderCore core;
        assert(core.Initialize(window, 64, 64));
        const std::uint64_t oldGeneration = core.DeviceGeneration();
        int lostCalls = 0;
        int restoredCalls = 0;
        ComPtr<ID3D11Buffer> recreatedResource;
        const auto callbackToken = core.RegisterDeviceResourceCallbacks(
            [&]
            {
                ++lostCalls;
                recreatedResource.Reset();
            },
            [&](ID3D11Device* restoredDevice, std::uint64_t generation)
            {
                assert(restoredDevice != nullptr);
                assert(core.IsReady());
                assert(generation > oldGeneration);
                D3D11_BUFFER_DESC description{};
                description.ByteWidth = 256;
                description.Usage = D3D11_USAGE_DEFAULT;
                description.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                assert(SUCCEEDED(restoredDevice->CreateBuffer(
                    &description, nullptr, &recreatedResource)));
                assert(recreatedResource != nullptr);
                D3D11_BUFFER_DESC actualDescription{};
                recreatedResource->GetDesc(&actualDescription);
                assert(actualDescription.ByteWidth == description.ByteWidth);
                ++restoredCalls;
                return true;
            });
        assert(callbackToken != 0);

        assert(core.ReportDeviceFailure(DXGI_ERROR_DEVICE_REMOVED));
        assert(core.IsDeviceLost());
        assert(core.Device() == nullptr);
        assert(core.Context() == nullptr);
        assert(core.DeviceFailureReason() == DXGI_ERROR_DEVICE_REMOVED);
        assert(lostCalls == 1);
        assert(core.RecoverDevice());
        assert(!core.IsDeviceLost());
        assert(core.Device() != nullptr);
        assert(core.Context() != nullptr);
        assert(core.DeviceGeneration() > oldGeneration);
        assert(restoredCalls == 1);

        assert(core.ReportDeviceFailure(DXGI_ERROR_DEVICE_RESET));
        assert(core.IsDeviceLost());
        assert(lostCalls == 2);
        assert(core.RecoverDevice());
        assert(restoredCalls == 2);
        core.UnregisterDeviceResourceCallbacks(callbackToken);
        core.Shutdown();
        assert(lostCalls == 2);
        DestroyWindow(window);
        UnregisterClassW(className, GetModuleHandleW(nullptr));
    }
}

int main()
{
    TestSubmissionOrderingAndRenderThread();
    TestDeferredComReleaseWaitsForEventQuery();
    TestShutdownDrainsPendingCpuRetirement();
    TestResizeAndRepeatedTargetRecreation();
    TestShutdownReinitializeRestoresRegisteredResources();
    TestDeviceLossAndResourceRecreation();
    return 0;
}
