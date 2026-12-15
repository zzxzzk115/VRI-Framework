-- All vrf_* option declarations, shared by the standalone build (root xmake.lua)
-- and by consumers that embed the framework via `includes("<vrf>/embed.lua")`.

option("vrf_loader_fbx")
    set_default(false)
    set_showmenu(true)
    set_description("Enable FBX model loading via OpenFBX")
option_end()

option("vrf_build_examples")
    set_default(true)
    set_showmenu(true)
    set_description("Enable VRI-Framework examples")
option_end()

option("vrf_build_benchmarks")
    set_default(false)
    set_showmenu(true)
    set_description("Build CPU asset-cache and BC7 comparison tools (adds libktx for the baseline)")
option_end()

option("vrf_build_tests")
    set_default(true)
    set_showmenu(true)
    set_description("Enable VRI-Framework tests")
option_end()

-- window backends (an abstract Window with SDL3 and/or GLFW implementations)
option("vrf_window_sdl3")
    set_default(true)
    set_showmenu(true)
    set_description("Build the SDL3 window backend")
option_end()

option("vrf_window_glfw")
    set_default(true)
    set_showmenu(true)
    set_description("Build the GLFW window backend")
option_end()

-- HTTP(S) download with retry and resume, and zip extraction (vrf/net/download.hpp), for
-- assets that are fetched at run time. Opt-in because it adds libcurl and miniz.
option("vrf_with_download")
    set_default(false)
    set_showmenu(true)
    set_description("Enable file download and zip extraction (libcurl, miniz)")
option_end()

-- KTX2 texture loading via libktx, a heavy dependency (CMake, astc-encoder, zstd). Opt-in so
-- the default build stays minimal; DDS and KTX1 always load through the vendored dds-ktx header.
option("vrf_loader_ktx2")
    set_default(false)
    set_showmenu(true)
    set_description("Enable the KTX2 texture loader (libktx)")
option_end()

-- Direct BC7 encoding. x86-64 uses ISPC with SSE2/AVX2 runtime dispatch;
-- other targets use the portable direct encoder. Neither path needs libktx.
option("vrf_bake_bc7")
    set_default(true)
    set_showmenu(true)
    set_description("Block-compress cached textures directly to BC7")
option_end()
option("vrf_bake_bc7_simd")
    set_default(true)
    set_showmenu(true)
    set_description("Use ISPC SIMD BC7 encoding on x86-64 (portable fallback elsewhere)")
option_end()

-- Optional Dear ImGui integration (Application onGui and RenderModule draw), using VRI's imgui
-- extension and the SDL3/GLFW platform backends for input.
option("vrf_with_imgui")
    set_default(true)
    set_showmenu(true)
    set_description("Enable the Dear ImGui integration")
option_end()

-- Optional vplot (vrf::PlotView): figures rendered into a GPU texture and, with vrf_with_imgui,
-- into an ImGui panel. Off by default because it pulls freetype and zlib and is needed only by
-- tools that plot (benchmark reports, profiling views).
option("vrf_with_vplot")
    set_default(false)
    set_showmenu(true)
    set_description("Enable the vplot plotting integration")
option_end()

-- Optional OpenXR support (vrf::xr): XrSystem device-creation probe and XrSession stereo rig
-- over VRI's interop extension (XR_KHR_vulkan_enable2 and wrapped swapchain images). The parts
-- of vrf::xr that do not depend on OpenXR (StereoRig, and SimStereoRig for desktop stereo
-- emulation) are always built. Vulkan backend only.
option("vrf_with_openxr")
    set_default(false)
    set_showmenu(true)
    set_description("Enable OpenXR support (vrf::xr XrSystem/XrSession; Vulkan, or Metal on Apple platforms)")
option_end()

-- Optional Tracy profiler integration (zones in the frame stream, frame graph
-- services, and XR session; VRF_ZONE for app code).
option("vrf_with_tracy")
    set_default(false)
    set_showmenu(true)
    set_description("Enable Tracy profiler zones")
option_end()

-- Optional Draco mesh decompression for the glTF loader (KHR_draco_mesh_compression),
-- via tinygltf's built-in draco integration. Opt-in so the default build stays minimal.
option("vrf_loader_draco")
    set_default(false)
    set_showmenu(true)
    set_description("Enable Draco-compressed glTF (KHR_draco_mesh_compression)")
option_end()

-- Re-cook the examples' shader variant libraries (.vshlib) from their .slang sources with the
-- vshadersystem `vshaderc` host tool and regenerate the committed byte headers. Opt-in, so the
-- default build needs no Slang toolchain.
option("vrf_cook_shaders")
    set_default(false)
    set_showmenu(true)
    set_description("Re-cook shader variant libraries (.vshlib) via vshaderc (needs vshadersystem~host)")
option_end()

-- VRI backend selection (forwarded to the vri package). Vulkan is the reference
-- backend (default on); the others are opt-in so only the used deps are pulled.
option("vrf_backend_vulkan")
    set_default(true)
    set_showmenu(true)
    set_description("Enable the Vulkan backend (vri package)")
option_end()

option("vrf_backend_gl")
    set_default(false)
    set_showmenu(true)
    set_description("Enable the OpenGL / OpenGL ES backend (vri package)")
option_end()

option("vrf_backend_wgpu")
    set_default(false)
    set_showmenu(true)
    set_description("Enable the WebGPU backend (vri package)")
option_end()

option("vrf_backend_d3d12")
    set_default(false)
    set_showmenu(true)
    set_description("Enable the Direct3D 12 backend (vri package, Windows only)")
option_end()

option("vrf_backend_metal")
    set_default(false)
    set_showmenu(true)
    set_description("Enable the native Metal backend (vri package, macOS only)")
option_end()

-- Shader metadata is independent of host Debug/Release and does not disable optimization.
option("vrf_shader_debug_info")
    set_default(true)
    set_showmenu(true)
    set_description("Embed shader source and debug info when cooking example shaders")
option_end()
