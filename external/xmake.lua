-- Dependency declarations. Packages resolve from the xmake-repo added in the top-level
-- xmake.lua. The vrf_backend_* options are forwarded to the vri package.

local vri_configs = {
    vulkan = has_config("vrf_backend_vulkan"),
    gl     = has_config("vrf_backend_gl"),
    wgpu   = has_config("vrf_backend_wgpu"),
    d3d12  = has_config("vrf_backend_d3d12"),
    metal  = has_config("vrf_backend_metal"),
}
-- Minimum v0.1.16 for bindless descriptor sets on Metal (argument buffers) and v0.1.18 for
-- Vulkan debug names and command labels without the validation layer.
add_requires("vri v0.5.1", {configs = vri_configs})

-- glm: math types used across the framework's public API.
add_requires("glm")

-- fg (skaarj1989/FrameGraph): the graph core of the vrf::fg module. Passes declare
-- create/read/write; fg culls and orders them and calls the transient-pool and barrier hooks
-- in vrf/fg. Public, because pass code includes <fg/FrameGraph.hpp>.
add_requires("fg")

-- vshadersystem: runtime loader for cooked shader libraries (.vshlib), which hold SPIR-V, WGSL
-- and DXBC/DXIL per shader variant, so that shaders can be keyed by mesh vertex attributes
-- (VTX_HAS_*). Prebuilt per platform; its use is confined to the framework's .cpp files.
-- Minimum v1.2.0 for tessellation entry points and v1.3.0 for shader source and line metadata
-- in release builds.
add_requires("vshadersystem v1.3.0", {configs = {debug = is_mode("debug")}})

-- Offline cook tool (the vshaderc CLI), optional: regenerates the committed .vshlib files and
-- strips them to the compiled-in backends at build time.
if has_config("vrf_cook_shaders") then
    add_requires("vshadersystem~host v1.3.0", {kind = "binary"})
end

-- Single-header asset loaders, used only inside the loader .cpp files. dds-ktx is vendored
-- under source/vrf/src/asset/loaders/thirdparty. The glTF loader uses the tinygltf 2.x API.
add_requires("stb")
add_requires("tinyobjloader")
add_requires("tinygltf 2.9.x")
if has_config("vrf_loader_fbx") then
    add_requires("openfbx v0.9")
end

-- Source-content keys for the shared derived cache (header-only use).
add_requires("xxhash")

-- libktx is only needed for KTX2 loading; BC7 baking encodes directly.
if has_config("vrf_loader_ktx2") or has_config("vrf_build_benchmarks") then
    add_requires("ktx", {configs = {ktx1 = true, ktx2 = true, shared = false}})
end
if has_config("vrf_bake_bc7") and has_config("vrf_bake_bc7_simd") and
   (is_arch("x86_64", "x64") and is_plat("windows", "linux", "macosx")) then
    add_requires("ispc 1.28.2", {host = true})
end

-- Run-time download (optional): libcurl for the transfer, miniz for zip archives.
if has_config("vrf_with_download") then
    add_requires("libcurl", "miniz")
end

-- Draco decompression (optional): tinygltf decodes KHR_draco_mesh_compression when linked with
-- draco.
if has_config("vrf_loader_draco") then
    add_requires("draco")
end

-- OpenXR loader for vrf::xr (optional). vulkan-headers provides the Vulkan types of the OpenXR
-- graphics-binding structs; vrf calls no Vulkan functions. On macOS the loader is a shared
-- library: the static one hides the libc++ exception RTTI from the application.
if has_config("vrf_with_openxr") then
    add_requires("openxr", {configs = {shared = is_plat("macosx")}})
    add_requires("vulkan-headers 1.4.335")
end

-- Tracy profiler (optional): CPU zones via vrf/core/profiling.hpp (VRF_ZONE).
if has_config("vrf_with_tracy") then
    add_requires("tracy")
end

-- Window backends (an abstract Window with SDL3 and/or GLFW implementations).
if has_config("vrf_window_sdl3") then
    add_requires("libsdl3") -- NOTE: the package is named "libsdl3", not "sdl3"
end
if has_config("vrf_window_glfw") then
    add_requires("glfw")
end

-- Optional Dear ImGui (VRI's imgui renderer + the SDL3/GLFW platform backends for input).
if has_config("vrf_with_imgui") then
    add_requires("imgui v1.92.5-docking", {configs = {
        sdl3 = has_config("vrf_window_sdl3"),
        glfw = has_config("vrf_window_glfw"),
    }})
end

-- Optional vplot. The package depends only on agg (vendored), freetype and zlib; its example,
-- which uses VRI, is not built, so the dependency graph stays acyclic.
if has_config("vrf_with_vplot") then
    -- Minimum 0.1.1: 0.1.0 finds its font only relative to the working directory and renders
    -- no text when used as a package.
    add_requires("vplot 0.1.1")
end

-- Native file-open dialog for the examples' model picker.
if has_config("vrf_build_examples") and has_config("vrf_with_imgui") then
    add_requires("nativefiledialog-extended")
end

-- Tests use doctest.
if has_config("vrf_build_tests") then
    add_requires("doctest")
end

-- Gaussian splatting loaders: GaussForge (a reduced fork without SOG, CLI and WASM support) and
-- Niantic's spz, both vendored as source under external/ and built as separate static
-- libraries.
--
-- Both are default targets because `xmake install` installs only default targets: vrf is a
-- static library, so a consumer of the Gaussian splat loader needs these archives next to it.
-- Their headers are private to gaussian_splat_loader.cpp, hence {install = false}; they are
-- listed so that the files appear in generated IDE projects.
add_requires("zlib")

target("spz")
    set_kind("static")
    add_headerfiles("spz/**.h", {install = false})
    add_includedirs("spz/src/cc", {public = true})
    add_files("spz/**.cc")
    add_packages("zlib", {public = true})
    set_targetdir("$(builddir)/$(plat)/$(arch)/$(mode)/spz")

target("GaussForge")
    set_kind("static")
    add_headerfiles("GaussForge/include/(gf/**.h)", {install = false})
    add_includedirs("GaussForge/include", {public = true})
    add_files("GaussForge/src/core/**.cpp", "GaussForge/src/io/**.cpp")
    remove_files("GaussForge/src/io/sog_*.cpp") -- SOG format is intentionally dropped (see vasset)
    add_deps("spz", {public = true})
    set_targetdir("$(builddir)/$(plat)/$(arch)/$(mode)/GaussForge")
