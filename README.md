# VRI-Framework

[![CI](https://github.com/zzxzzk115/VRI-Framework/actions/workflows/ci.yml/badge.svg)](https://github.com/zzxzzk115/VRI-Framework/actions/workflows/ci.yml)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-blue.svg)](https://en.cppreference.com/w/cpp/23)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

High-level rendering capabilities over [VRI](https://github.com/zzxzzk115/VRI), a
cross-API render hardware interface (RHI).

VRI-Framework (`vrf`) is the reusable layer between a raw RHI and a renderer. It wraps
VRI's C ABI in a C++23 library that provides RAII resources, a frame graph, GPU profiling,
multi-queue submission, a bindless descriptor table, a ray-tracing stack and an OpenXR
lifecycle. An application or engine composes these parts into its own renderer.

`vrf` is not a renderer and not a game engine. It ships no frame pipeline, scene graph,
material runtime or shading model. It provides the building blocks; the application owns
the passes, the scene and the shaders. Its scope corresponds to Vulkan, VMA and a frame
graph library behind one C++ API that is portable across VRI's backends.

Errors are returned as `vrf::Expected<T>` (`std::expected<T, Error>`); the API does not
throw exceptions. Every GPU object is move-only and managed by RAII.

---

## Showcase

![Offline GPU Gaussian splatting of the hornedlizard SPZ fixture (786,233 splats), with a fixed camera and a 1280×720 output.](docs/images/showcase.webp)

Offline GPU Gaussian splatting of the hornedlizard SPZ fixture (786,233 splats), with a fixed camera and a 1280×720 output.

## Capabilities

### Core
- `Expected<T>` / `Error` result type and `MakeError` helpers, forming one error model.
- Settable log sink (route into spdlog, a file, …), glm math aliases, `Extent2D`.
- CPU profiling zones (`VRF_ZONE`) that compile to nothing without Tracy.

### Platform
- Abstract `Window` with SDL3 and GLFW backends, yielding a `VriWindowHandle`.

### GPU: RHI capabilities
- **Device and presentation**: `RenderDevice` (graphics, compute and transfer queues),
  `Swapchain`, single-shot `Frame` and N-frames-in-flight `FrameStream` (timeline-synced).
- **RAII handles**: `Unique<T>` owns raw `Vri*` resources (`UniqueBuffer`/`Texture`/
  `Descriptor`/`Pipeline`/…); implicit `T*` conversion for VRI calls, freed on scope exit.
- **Fluent builders**: `GraphicsPipelineBuilder`, `ComputePipelineBuilder`,
  `PipelineLayoutBuilder`, `BufferBuilder`, `TextureBuilder`, with backend-agnostic
  `ShaderVariants` (SPIR-V / WGSL / D3D12), so that pipelines are not tied to one API.
- **Shaders**: `ShaderLibrary` resolves offline-cooked `.vshlib` variants; attribute-driven
  `GpuVertexLayout` selects the matching `VTX_HAS_*` permutation from a mesh's layout.
- **Descriptor table**: `DescriptorTable` is an indexed set that uses hardware bindless
  (a runtime-sized, partially-bound array) when the device supports it, and a fixed-capacity
  array otherwise. The API and the shader are the same in both cases.
- **Caches**: a generic desc-keyed `ResourceCache` of RAII handles (keyed by value, not by a
  hash, so no collision aliasing) and `SamplerCache` on top of it.
- **GPU profiling**: `GpuProfiler` provides nestable `VRF_GPU_ZONE(cmd, name)` timestamp zones
  with per-frame readback; it is a no-op on backends without timestamp queries.
- **Ray tracing**: `Blas`/`Tlas` (split create/build for per-frame TLAS rebuilds),
  `RayTracingPipeline` and its builder (owns the SBT), over VRI's ray-tracing extension.
- **Uploads and readback**: `UploadMesh`/`UploadTexture`, `ImmediateSubmit`, `ReadbackTexture`
  / `SaveTextureToPng`.
- **UI**: a native `Hud` (stb_easy_font, no ImGui dependency) for in-game / VR overlays, and
  an optional `ImGuiBackend` for host-driven frame loops.

### Frame graph (`fg`)
- Resource types (`fg::Texture`/`fg::Buffer`) that track their own `VriAccessLayoutStage` and
  emit explicit barriers, driven by packed per-pass access declarations.
- `RenderContext`: dynamic rendering, descriptor-set allocation/binding, multiview/stereo.
- `TransientResources`: desc-keyed pooling with idle eviction; `importTexture` brings external
  (swapchain / XR / history) targets into a frame's graph.

### XR / VR
- `StereoRig` interface with two implementations: `SimStereoRig` (desktop emulation) and
  `XrSession` (a live OpenXR session as a 2-layer stereo target).
- `VrDriver`: a single façade over the OpenXR lifecycle (runtime probe, device-creation
  hooks, session enter/exit, sim fallback), so that application code does not use OpenXR types.
- OpenXR is opt-in (`vrf_with_openxr`); without it, stereo modes run on the simulator rig.

### Assets & loaders
- Loader-agnostic SoA `Mesh`, a multi-shading-model `Material` (`std::variant` over Unlit /
  PBR-MetallicRoughness / PBR-SpecularGlossiness / Phong), `Texture`, `Light`, `GaussianSplat`.
- Raw loaders (file to data, third-party headers confined to `.cpp`): `LoadObj`, `LoadGltf`,
  `LoadImage` (png/jpg/hdr), `LoadKtxDds` (DDS + KTX1), opt-in `LoadKtx2` (libktx)
  and `LoadFbx` (OpenFBX). FBX bakes static node/geometric transforms, keeps source
  axes, optionally converts units to meters, and preserves compressed DDS mip chains.
  It requires normals and UVs and supports triangles/convex quads; animation,
  embedded-texture extraction and arbitrary polygon tessellation are not implemented.
  `FbxMaterialConvention::OrcaMetallicRoughness` is explicit, so ordinary Phong
  FBX files are not misinterpreted as ORCA materials. `LoadFbx` is called directly;
  the glTF/OBJ bake-cache dispatcher does not handle FBX.
- [`LoadModelCached`](docs/asset_cache.md) shares generated tangents and textures by content;
  direct SIMD BC7 encoding avoids the UASTC intermediate. Whole-mesh caching remains opt-in.
- **3D Gaussian splatting** via the vendored GaussForge (with Niantic spz) stack: `LoadGaussianSplat`
  dispatches by extension across `.ply` / `.compressed.ply` / `.spz` / `.splat` / `.ksplat`
  (the `.sog` WebP-container format is not included, matching the reference build).

### App
- `Application`: a window and present loop, used by the examples.
- `RenderModule`: the embeddable render layer (device, swapchain, frame and depth) driven by a
  host engine's own window and loop; it owns neither the window nor the loop.

---

## Quick start

```cpp
#include <vrf/vrf.hpp>

auto device = vrf::RenderDevice::Create({.api = vrf::GraphicsApi::Vulkan});
if (!device) return fail(device.error().message);

vrf::UniqueBuffer vbo {*device, *vrf::BufferBuilder{}
    .SetSize(size).SetUsage(VriBufferUsage_VertexBuffer)
    .SetMemoryLocation(VriMemoryLocation_HostUpload).Build(*device)};
// ...freed automatically; no manual Destroy.
```

See `examples/` for complete programs (triangle, deferred frame graph, ray tracing, compute,
OpenXR, gaussian splatting).

## Building

Requires [xmake](https://xmake.io). Dependencies (including the `vri` package) resolve from the
author's xmake-repo, which `xmake.lua` registers.

```sh
xmake f -c                       # configure (Vulkan backend by default)
xmake build                      # vrf static library + examples + tests
xmake run vrf_example_triangle
```

### Options

| Option | Default | Description |
|---|---|---|
| `vrf_window_sdl3` / `vrf_window_glfw` | `true` | Window backends |
| `vrf_backend_vulkan` | `true` | Reference VRI backend |
| `vrf_backend_gl` / `_wgpu` / `_d3d12` / `_metal` | `false` | Opt-in VRI backends |
| `vrf_with_openxr` | `false` | OpenXR (VR/stereo) support, on Vulkan, or Metal on macOS |
| `vrf_with_imgui` | `true` | Dear ImGui backend |
| `vrf_with_tracy` | `false` | Tracy CPU profiling zones |
| `vrf_with_download` | `false` | File download with retry and resume, zip extraction (libcurl, miniz) |
| `vrf_loader_ktx2` | `false` | KTX2 texture loader (libktx; heavy) |
| `vrf_loader_draco` | `false` | Draco-compressed glTF |
| `vrf_loader_fbx` | `false` | Static FBX via OpenFBX v0.9; includes explicit ORCA material convention |
| `vrf_bake_bc7` / `vrf_bake_bc7_simd` | `true` | Direct BC7 baking / x86-64 SIMD encoding |
| `vrf_build_benchmarks` | `false` | CPU cache and BC7 comparison tools |
| `vrf_cook_shaders` | `false` | Re-cook `.vshlib` shader variants via `vshaderc` |
| `vrf_shader_debug_info` | `true` | Embed shader source/line metadata when re-cooking, including Release |
| `vrf_build_examples` / `vrf_build_tests` | `true` | Build examples / tests |

Backend and window are also selectable at runtime:

```sh
VRI_API=vulkan  xmake run vrf_example_model_viewer path/to/model.gltf   # VRI's backend env var
VRF_WINDOW=glfw xmake run vrf_example_model_viewer                      # window backend
```

## Examples

`triangle`, `rt_triangle`, `xr_triangle`, `model_viewer` (OBJ/glTF), `framegraph_deferred`,
`compute_saxpy`, `compute_rayquery`, `rt_inpaint`, `gaussian_splat`, `gaussian_rt`
(run as `vrf_example_<name>`).

### Offline Gaussian splat rendering

Render a PLY, SPZ or SPLAT file directly to PNG without creating a window or swapchain:

```sh
xmake build -y -j4 vrf_example_gaussian_splat
VRF_SPLAT_OFFLINE=1 VRF_EXAMPLE_SCREENSHOT=/tmp/splat.png \
  VRF_SPLAT_CAPTURE_ANGLE=1.55 VRF_SPLAT_CAPTURE_HEIGHT=1.0 \
  VRF_SPLAT_CAPTURE_RADIUS=1.85 \
  xmake run vrf_example_gaussian_splat /path/to/model.spz
```

Offline mode requires `VRF_EXAMPLE_SCREENSHOT` and renders one 1280×720 frame. Omit
`VRF_SPLAT_OFFLINE` for the interactive example. Projection and Gaussian pixel radii
use the render-target extent; the far plane follows the scene bounds to retain distant splats.

| Capture setting | Meaning | Default |
| --- | --- | --- |
| `VRF_SPLAT_CAPTURE_ANGLE` | Orbit angle in radians | Animated orbit |
| `VRF_SPLAT_CAPTURE_HEIGHT` | Camera height | `0.8` |
| `VRF_SPLAT_CAPTURE_RADIUS` | Horizontal orbit radius | `3.2` |

Camera overrides apply when a screenshot path is set. Invalid values use the defaults;
the radius must be positive. The screenshot above uses the
[`hornedlizard.spz` sample from vasset](https://github.com/zzxzzk115/vasset/blob/master/resources/splats/hornedlizard.spz).


## Layout

```
source/vrf/include/vrf/
  core/       Expected/Error, logging, glm math, profiling zones
  platform/   Window (SDL3 + GLFW)
  gpu/        RenderDevice, Swapchain, Frame/FrameStream, RenderModule, RAII handles,
              builders/, DescriptorTable, SamplerCache/ResourceCache, GpuProfiler,
              ray tracing, HUD, ImGui backend, uploads, screenshot, shader library
  fg/         frame graph: resource state tracking, RenderContext, transient pooling
  xr/         StereoRig (sim + OpenXR), VrDriver, stereo math
  asset/      mesh, material, texture, light, gaussian_splat, loaders/
  app/        Application (RenderModule lives in gpu/)
examples/     runnable samples (Slang shaders)
tests/        doctest suite (GPU cases self-skip without a device)
```

## License

MIT. See [LICENSE](LICENSE).

## Nsight / RenderDoc annotations in Release

`GpuProfiler::BeginZone` / `EndZone` emit nested VRI tool markers in Debug and
Release, independently of timestamp availability and query capacity.
`GpuProfiler::Create(device, framesInFlight, maxZones, false)` disables timestamps
while keeping markers. `Enabled()` reports timestamp collection only; call the zone
methods unconditionally to obtain annotations. `GpuDebugGroup` provides a
standalone RAII marker with no profiler or timestamp allocation.

Pipeline builders accept `SetDebugName("pass / variant")`; `ResolvedShader::debugName`
provides a shader ID, entry point and variant hash. Transient textures and
buffers also receive stable shape-based names. VRI 0.1.18 sends these annotations
to Vulkan without requiring validation. Shader source profiling separately needs
a library cooked with vshaderc 1.3.0 `--debug-info`; use `--optimize` if high Slang
optimization is desired. C++ Release mode and validation do not control shader
debug metadata. Set `--vrf_cook_shaders=y` to regenerate the example libraries;
`--vrf_shader_debug_info=n` opts out of embedding source metadata.
