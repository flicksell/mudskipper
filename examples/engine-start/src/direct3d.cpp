#include "direct3d.hpp"

#ifdef _WIN32

#define NOMINMAX
#include <directx/d3dx12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <fmt/format.h>

using Microsoft::WRL::ComPtr;

bool try_direct3d(std::string& what) {
  what = "no Direct3D 12 adapter";
  ComPtr<IDXGIFactory6> factory;
  if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) return true;

  // The fastest graphics card first, and Windows' own software adapter (WARP) when there is none.
  ComPtr<IDXGIAdapter1> adapter;
  ComPtr<ID3D12Device> device;
  for (UINT at = 0; !device && factory->EnumAdapterByGpuPreference(at, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                                   IID_PPV_ARGS(&adapter)) == S_OK; ++at) {
    D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device));
  }
  if (!device) {
    if (FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)))) return true;
    if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)))) return true;
  }

  const CD3DX12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE_UPLOAD);
  const CD3DX12_RESOURCE_DESC description = CD3DX12_RESOURCE_DESC::Buffer(65536);
  ComPtr<ID3D12Resource> buffer;
  const HRESULT made = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &description,
                                                       D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                       IID_PPV_ARGS(&buffer));
  DXGI_ADAPTER_DESC1 about{};
  adapter->GetDesc1(&about);
  std::string name;
  for (const wchar_t* c = about.Description; *c != 0; ++c) name += *c < 128 ? static_cast<char>(*c) : '?';
  what = fmt::format("Direct3D 12 on {}", name);
  return SUCCEEDED(made);
}

#else

bool try_direct3d(std::string& what) {
  what = "Direct3D 12 is on Windows only";
  return true;
}

#endif
