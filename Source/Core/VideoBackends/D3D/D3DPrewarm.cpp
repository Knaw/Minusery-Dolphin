// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "VideoBackends/D3D/D3DPrewarm.h"

#include <array>
#include <future>
#include <memory>
#include <mutex>
#include <vector>

#include "Common/DynamicLibrary.h"
#include "Common/Logging/Log.h"
#include "Common/Thread.h"

namespace DX11::D3D
{
namespace
{
// The same as what D3D::Create asks for.
constexpr std::array<D3D_FEATURE_LEVEL, 3> FEATURE_LEVELS{
    D3D_FEATURE_LEVEL_11_0,
    D3D_FEATURE_LEVEL_10_1,
    D3D_FEATURE_LEVEL_10_0,
};

class Prewarm
{
public:
  explicit Prewarm(u32 adapter_index) : m_adapter_index(adapter_index)
  {
    m_device_future = std::async(std::launch::async, [this] { return CreateDevice(); }).share();
    m_display_future = std::async(std::launch::async, [this] { LoadDisplayDrivers(); }).share();
  }
  ~Prewarm()
  {
    m_display_future.wait();
    m_device_future.wait();
  }

  u32 GetAdapterIndex() const { return m_adapter_index; }
  PrewarmedDevice GetDevice() const { return m_device_future.get(); }

private:
  ComPtr<ID3D11Device> CreateDevice(IDXGIAdapter* adapter)
  {
    PFN_D3D11_CREATE_DEVICE create_device;
    ComPtr<ID3D11Device> device;
    if (!m_d3d11_library.GetSymbol("D3D11CreateDevice", &create_device) ||
        FAILED(create_device(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, FEATURE_LEVELS.data(),
                             static_cast<UINT>(FEATURE_LEVELS.size()), D3D11_SDK_VERSION, &device,
                             nullptr, nullptr)))
    {
      return nullptr;
    }
    return device;
  }

  ComPtr<IDXGIFactory> CreateFactory()
  {
    HRESULT(WINAPI * create_factory)(UINT, REFIID, void**);
    ComPtr<IDXGIFactory> factory;
    if (!m_dxgi_library.GetSymbol("CreateDXGIFactory2", &create_factory) ||
        FAILED(create_factory(0, IID_PPV_ARGS(&factory))))
    {
      return nullptr;
    }
    return factory;
  }

  // The device that the game will use.
  PrewarmedDevice CreateDevice()
  {
    Common::SetCurrentThreadName("D3D11 prewarm");
    PrewarmedDevice result;
    ComPtr<IDXGIAdapter> adapter;
    result.factory = CreateFactory();
    if (result.factory && SUCCEEDED(result.factory->EnumAdapters(m_adapter_index, &adapter)))
      result.device = CreateDevice(adapter.Get());
    INFO_LOG_FMT(VIDEO, "Prewarm: {}", result.device ? "device created" : "no device");
    return result;
  }

  // If the screen is connected to another adapter, showing a picture there needs its driver too.
  void LoadDisplayDrivers()
  {
    Common::SetCurrentThreadName("D3D11 prewarm display");
    const ComPtr<IDXGIFactory> factory = CreateFactory();
    ComPtr<IDXGIAdapter> adapter;
    for (u32 i = 0; factory && SUCCEEDED(factory->EnumAdapters(i, &adapter)); ++i)
    {
      ComPtr<IDXGIOutput> output;
      if (i == m_adapter_index || FAILED(adapter->EnumOutputs(0, &output)))
        continue;
      m_display_devices.push_back(CreateDevice(adapter.Get()));
      INFO_LOG_FMT(VIDEO, "Prewarm: driver of display adapter {} loaded", i);
    }
  }

  // The libraries have to be closed last.
  Common::DynamicLibrary m_dxgi_library{"dxgi.dll"};
  Common::DynamicLibrary m_d3d11_library{"d3d11.dll"};
  Common::DynamicLibrary m_compiler_library{D3DCOMPILER_DLL_A};
  const u32 m_adapter_index;
  std::vector<ComPtr<ID3D11Device>> m_display_devices;
  std::shared_future<PrewarmedDevice> m_device_future;
  std::shared_future<void> m_display_future;
};

std::mutex s_mutex;
std::shared_ptr<Prewarm> s_prewarm;
}  // namespace

void StartPrewarm(u32 adapter_index)
{
  std::lock_guard lock{s_mutex};
  if (s_prewarm && s_prewarm->GetAdapterIndex() == adapter_index)
    return;
  s_prewarm = std::make_shared<Prewarm>(adapter_index);
}

void EndPrewarm()
{
  std::shared_ptr<Prewarm> prewarm;
  std::lock_guard lock{s_mutex};
  prewarm.swap(s_prewarm);
}

PrewarmedDevice GetPrewarmedDevice(u32 adapter_index)
{
  std::shared_ptr<Prewarm> prewarm;
  {
    std::lock_guard lock{s_mutex};
    prewarm = s_prewarm;
  }
  if (!prewarm || prewarm->GetAdapterIndex() != adapter_index)
    return {};
  PrewarmedDevice result = prewarm->GetDevice();
  // This may have been waiting for hours. If the driver was updated since then, for example, the
  // device can't be used anymore.
  if (result.device && FAILED(result.device->GetDeviceRemovedReason()))
    return {};
  return result;
}
}  // namespace DX11::D3D
