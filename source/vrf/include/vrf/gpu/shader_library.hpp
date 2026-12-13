/*
 * shader_library.hpp - runtime shader-variant selection over a cooked .vshlib.
 *
 * The framework does not assume a single monolithic shader. A .vshlib, produced offline by
 * vshadersystem's `vshaderc build` with all keyword permutations included, is loaded here; a
 * variant is then resolved at draw-setup time by (shaderId, stage, keyword values). The keyword set
 * is typically derived from a mesh's vertex layout (ShaderKeywordsForVertexLayout yields
 * VTX_HAS_NORMAL, VTX_HAS_TANGENT, ...), so a mesh without normals selects the variant whose shader
 * has no normal input.
 *
 * vshadersystem is confined to the .cpp (PImpl): the runtime loader links spirv-cross, glslang and
 * xxhash, which do not belong in the public API. A resolved variant provides the bytecode for each
 * target the library was cooked for (SPIR-V, optionally WGSL, DXBC and DXIL), in the form
 * GraphicsPipelineBuilder::AddShaderVariants accepts.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "vrf/core/result.hpp"
#include "vrf/gpu/shader_reflection.hpp"
#include "vrf/gpu/vertex_layout.hpp"

namespace vrf
{
    // A permutation keyword and its value (bool keywords use 0/1). Names must match the
    // [VshKeyword(...)] declarations in the cooked shader (e.g. "VTX_HAS_NORMAL").
    struct ShaderKeyword
    {
        std::string name;
        uint32_t    value = 0;
    };

    enum class ShaderStage
    {
        Vertex,
        Fragment,
        Geometry,
        // Tessellation control and evaluation (HLSL hull and domain). Cooking these requires a
        // vshadersystem that maps SLANG_STAGE_HULL and SLANG_STAGE_DOMAIN; other cookers drop such
        // entry points, in which case Resolve() reports "not found".
        TessControl,
        TessEval,
        Compute,
        Task,
        Mesh,
        RayGen,
        Miss,
        ClosestHit,
        AnyHit,
        Intersection,
    };

    // A resolved variant's bytecode. The pointers are owned by the ShaderLibrary and stay valid for
    // its lifetime; they can be copied into a ShaderVariants for the pipeline builder. A target is
    // null if the library was not cooked for it or was stripped of it.
    struct ResolvedShader
    {
        const void* spirv     = nullptr;
        size_t      spirvSize = 0; // bytes
        const void* wgsl      = nullptr;
        size_t      wgslSize  = 0; // bytes
        const void* dxbc      = nullptr;
        size_t      dxbcSize  = 0; // bytes (Direct3D 12, SM5.1)
        const void* dxil      = nullptr;
        size_t      dxilSize  = 0; // bytes (Direct3D 12, SM6.0)
        std::string entryPoint;    // pipeline entry-point name stored in the variant

        // The shader's declared bindings, owned by the library. Null only for a .vshlib cooked
        // without a reflection section.
        //
        // Format v1.2.1 files carry per-variant reflection. Format v1.2.0 files repeat the base
        // variant's table even when a keyword adds or removes a binding; such files must be
        // recooked before keyword-dependent layouts are derived from them. Both formats are covered
        // by tests/test_shader_reflection.cpp.
        const ShaderReflection* reflection = nullptr;

        // True when every declared permute keyword resolved to 0. This identifies the base
        // configuration; it does not indicate the cooker version or reflection accuracy.
        bool isBaseVariant = false;

        std::string debugName; // shader identity, entry point and cooked variant hash
    };

    // The keywords the framework derives from a vertex layout. They must match the keyword set the
    // shader declares, because the .vshlib contains permutations of the declared keywords only.
    // ShaderLibrary::Resolve also intersects them with each shader's declared set, so a shader may
    // declare a subset without a hash mismatch.
    [[nodiscard]] std::vector<ShaderKeyword> ShaderKeywordsForVertexLayout(const GpuVertexLayout& layout);

    class ShaderLibrary
    {
    public:
        ShaderLibrary();
        ~ShaderLibrary();
        ShaderLibrary(ShaderLibrary&&) noexcept;
        ShaderLibrary& operator=(ShaderLibrary&&) noexcept;
        ShaderLibrary(const ShaderLibrary&)            = delete;
        ShaderLibrary& operator=(const ShaderLibrary&) = delete;

        // Load a cooked .vshlib from memory, for example an embedded byte array. All variants are
        // decoded up front, so Resolve is a lookup.
        [[nodiscard]] static Expected<ShaderLibrary> LoadFromMemory(const void* data, size_t size);

        // Load a cooked .vshlib shipped as a runtime asset file.
        [[nodiscard]] static Expected<ShaderLibrary> LoadFromFile(const std::string& path);

        // Resolve one stage of a shader for the given keyword values. `shaderId` is the path the
        // shader was cooked under, relative to --shader_root, without the .slang extension and with
        // forward slashes (e.g. "mesh"). Only keywords the shader declares are used; missing ones
        // default to 0.
        [[nodiscard]] Expected<ResolvedShader>
        Resolve(std::string_view shaderId, ShaderStage stage, const std::vector<ShaderKeyword>& keywords) const;

        // For asset records that preserve the cooker's stable ID hash instead of its source path.
        [[nodiscard]] Expected<ResolvedShader>
        ResolveHash(uint64_t shaderIdHash, ShaderStage stage, const std::vector<ShaderKeyword>& keywords) const;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
} // namespace vrf
