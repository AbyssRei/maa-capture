#pragma once
// Test-only private-member access via explicit template instantiation. This
// does not alter the upper source or header; portability outside MSVC is not assumed.
#include "FramePoolScreencap.h"
#include "maa-capture/Windows/FramePoolScreencap.h"
namespace audit_access {
using Upper=upstream_audit::FramePoolScreencap;
template <typename Tag, typename Tag::type Pointer>
struct Reveal { friend typename Tag::type member(Tag) { return Pointer; } };
struct Uninit { using type=void (Upper::*)(); friend type member(Uninit); };
struct Cache { using type=cv::Mat Upper::*; friend type member(Cache); };
struct Device { using type=winrt::com_ptr<ID3D11Device> Upper::*; friend type member(Device); };
struct Context { using type=winrt::com_ptr<ID3D11DeviceContext> Upper::*; friend type member(Context); };
struct Swap { using type=winrt::com_ptr<IDXGISwapChain> Upper::*; friend type member(Swap); };
template struct Reveal<Uninit,&Upper::uninit>;
template struct Reveal<Cache,&Upper::cached_image_>;
template struct Reveal<Device,&Upper::d3d_device_>;
template struct Reveal<Context,&Upper::d3d_context_>;
template struct Reveal<Swap,&Upper::dxgi_swap_chain_>;
using Local=mws::FramePoolScreencap;
struct LocalDevice { using type=winrt::com_ptr<ID3D11Device> Local::*; friend type member(LocalDevice); };
struct LocalContext { using type=winrt::com_ptr<ID3D11DeviceContext> Local::*; friend type member(LocalContext); };
struct LocalNativeTime { using type=int64_t Local::*; friend type member(LocalNativeTime); };
template struct Reveal<LocalDevice,&Local::d3d_device_>;
template struct Reveal<LocalContext,&Local::d3d_context_>;
template struct Reveal<LocalNativeTime,&Local::native_sample_time_>;
}
