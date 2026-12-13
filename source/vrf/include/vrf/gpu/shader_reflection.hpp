/*
 * shader_reflection.hpp - what a cooked shader declares about its own bindings.
 *
 * Cooked metadata includes descriptors, constant blocks, vertex inputs, material render state and
 * compute local size. Exposing it allows consumers to derive layouts and state from the same
 * artifact as the bytecode instead of from separate hand-written declarations. The contract is
 * documented on ResolvedShader::reflection: vshadersystem v1.2.1 files carry a table per variant,
 * whereas v1.2.0 files share the base variant's table across all variants and must be recooked
 * before keyword-dependent layouts are derived.
 *
 * The types here mirror the cooker's structures; they are not vshadersystem's own types. That
 * library is confined to shader_library.cpp (PImpl) so that its headers, and the spirv-cross and
 * glslang headers they include, stay out of vrf's public API. The mirror does not translate into
 * VriDescriptorType: it reports what the shader declares, and the interpretation for a particular
 * pipeline layout is left to the code that builds the layout.
 */
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vrf
{
    enum class DescriptorKind : uint8_t
    {
        UniformBuffer,
        StorageBuffer,
        SampledImage,
        StorageImage,
        Sampler,
        // Vulkan's combined sampler. Slang/HLSL sources normally produce a separate SampledImage
        // and Sampler pair instead, so a consumer must handle both forms.
        CombinedImageSampler,
        AccelerationStructure,
        Unknown,
    };

    enum class ResourceAccess : uint8_t
    {
        Unknown,
        ReadOnly,
        WriteOnly,
        ReadWrite,
    };

    // The sampled view dimension of an image descriptor; Unknown for everything else.
    enum class ReflectedTextureType : uint8_t
    {
        Tex2D,
        TexCube,
        Tex3D,
        Tex2DArray,
        Unknown,
    };

    // The pipeline stages that see a binding. The bit positions are those of the cooker, so a mask
    // read from a .vshlib needs no translation. shader_library.cpp checks each one against
    // vshadersystem's enum with static_assert, so a renumbering in the cooker fails the build
    // instead of shifting the stage masks.
    enum class ShaderStageMask : uint32_t
    {
        None         = 0,
        Vertex       = 1u << 0,
        Fragment     = 1u << 1,
        Geometry     = 1u << 2,
        Compute      = 1u << 3,
        Task         = 1u << 4,
        Mesh         = 1u << 5,
        RayGen       = 1u << 6,
        Miss         = 1u << 7,
        ClosestHit   = 1u << 8,
        AnyHit       = 1u << 9,
        Intersection = 1u << 10,
        TessControl  = 1u << 11,
        TessEval     = 1u << 12,
    };

    [[nodiscard]] constexpr bool HasStage(ShaderStageMask mask, ShaderStageMask stage) noexcept
    {
        return (static_cast<uint32_t>(mask) & static_cast<uint32_t>(stage)) != 0;
    }

    struct ReflectedDescriptor
    {
        std::string name;
        uint32_t    set {0};
        uint32_t    binding {0};
        uint32_t    count {1}; // array size; 1 for a scalar binding

        DescriptorKind       kind {DescriptorKind::Unknown};
        ResourceAccess       access {ResourceAccess::Unknown};
        ShaderStageMask      stageFlags {ShaderStageMask::None};
        bool                 runtimeSized {false};
        ReflectedTextureType textureType {ReflectedTextureType::Unknown};
    };

    struct ReflectedBlockMember
    {
        std::string name;
        uint32_t    offset {0};
        uint32_t    size {0};
    };

    // A constant block: either a uniform buffer or, with pushConstant set, a push-constant range.
    struct ReflectedBlock
    {
        std::string name;
        uint32_t    set {0};
        uint32_t    binding {0};
        uint32_t    size {0}; // bytes
        bool        pushConstant {false};

        ShaderStageMask                   stageFlags {ShaderStageMask::None};
        std::vector<ReflectedBlockMember> members;
    };

    enum class ReflectedParamType : uint8_t
    {
        Float,
        Vec2,
        Vec3,
        Vec4,
        Int,
        UInt,
        Bool,
        Mat3,
        Mat4,
    };

    struct ReflectedVertexInput
    {
        std::string        name;
        std::string        semantic;
        uint32_t           location {0};
        ReflectedParamType type {ReflectedParamType::Float};
    };

    enum class ReflectedCompareOp : uint8_t
    {
        Never,
        Less,
        Equal,
        LessOrEqual,
        Greater,
        NotEqual,
        GreaterOrEqual,
        Always,
    };

    enum class ReflectedCullMode : uint8_t
    {
        None,
        Back,
        Front,
    };

    enum class ReflectedBlendFactor : uint8_t
    {
        Zero,
        One,
        SrcColor,
        OneMinusSrcColor,
        DstColor,
        OneMinusDstColor,
        SrcAlpha,
        OneMinusSrcAlpha,
        DstAlpha,
        OneMinusDstAlpha,
    };

    enum class ReflectedBlendOp : uint8_t
    {
        Add,
        Subtract,
        ReverseSubtract,
        Min,
        Max,
    };

    // Cooked material state, kept in cooker terms like the descriptor reflection. Consumers map it
    // to their pipeline API; loading must not replace authored state with defaults.
    struct ReflectedRenderState
    {
        bool                 depthTest {true};
        bool                 depthWrite {true};
        ReflectedCompareOp   depthFunc {ReflectedCompareOp::LessOrEqual};
        ReflectedCullMode    cull {ReflectedCullMode::Back};
        bool                 blendEnable {false};
        ReflectedBlendFactor srcColor {ReflectedBlendFactor::One};
        ReflectedBlendFactor dstColor {ReflectedBlendFactor::Zero};
        ReflectedBlendOp     colorOp {ReflectedBlendOp::Add};
        ReflectedBlendFactor srcAlpha {ReflectedBlendFactor::One};
        ReflectedBlendFactor dstAlpha {ReflectedBlendFactor::Zero};
        ReflectedBlendOp     alphaOp {ReflectedBlendOp::Add};
        uint8_t              colorMask {0x0f}; // RGBA occupy bits 0..3.
        bool                 alphaToCoverage {false};
        float                depthBiasFactor {0.0f};
        float                depthBiasUnits {0.0f};
    };

    struct ShaderReflection
    {
        std::vector<ReflectedDescriptor> descriptors;
        std::vector<ReflectedBlock>      blocks;

        bool     hasLocalSize {false};
        uint32_t localSize[3] {1, 1, 1};

        std::vector<ReflectedVertexInput> vertexInputs;
        ReflectedRenderState              renderState;

        // Both return null when nothing matches in this table. For v1.2.1 files this is the
        // resolved variant's table. For v1.2.0 files it describes the base variant only, so a null
        // result does not establish absence from a non-base variant. See the contract on
        // ResolvedShader::reflection.
        [[nodiscard]] const ReflectedDescriptor* Find(std::string_view name) const
        {
            for (const ReflectedDescriptor& d : descriptors)
                if (d.name == name)
                    return &d;
            return nullptr;
        }

        [[nodiscard]] const ReflectedDescriptor* FindAt(uint32_t set, uint32_t binding) const
        {
            for (const ReflectedDescriptor& d : descriptors)
                if (d.set == set && d.binding == binding)
                    return &d;
            return nullptr;
        }
    };
} // namespace vrf
