#include "vrf/gpu/shader_library.hpp"

#include <fstream>
#include <unordered_map>

#include <vshadersystem/shader_id.hpp>
#include <vshadersystem/types.hpp>
#include <vshadersystem/variant_key.hpp>
#include <vshadersystem/vsh_format.hpp>

namespace vrf
{
    namespace
    {
        namespace vsh = vshadersystem;

        Expected<vsh::ShaderStage> ToVshStage(ShaderStage stage)
        {
            switch (stage)
            {
                case ShaderStage::Vertex:
                    return vsh::ShaderStage::eVert;
                case ShaderStage::Fragment:
                    return vsh::ShaderStage::eFrag;
                case ShaderStage::Geometry:
                    return vsh::ShaderStage::eGeom;
                // Requires a cooker that maps hull and domain stages. Other cookers drop these
                // entry points, in which case Resolve() reports "not found" for these stages.
                case ShaderStage::TessControl:
                    return vsh::ShaderStage::eHull;
                case ShaderStage::TessEval:
                    return vsh::ShaderStage::eDomain;
                case ShaderStage::Compute:
                    return vsh::ShaderStage::eComp;
                case ShaderStage::Task:
                    return vsh::ShaderStage::eTask;
                case ShaderStage::Mesh:
                    return vsh::ShaderStage::eMesh;
                case ShaderStage::RayGen:
                    return vsh::ShaderStage::eRgen;
                case ShaderStage::Miss:
                    return vsh::ShaderStage::eRmiss;
                case ShaderStage::ClosestHit:
                    return vsh::ShaderStage::eRchit;
                case ShaderStage::AnyHit:
                    return vsh::ShaderStage::eRahit;
                case ShaderStage::Intersection:
                    return vsh::ShaderStage::eRint;
            }
            return MakeError(VriResult_InvalidArgument, "ShaderLibrary: unknown shader stage");
        }

        // Combine a shader-id hash with a stage into a single map key.
        uint64_t ShaderStageKey(uint64_t shaderIdHash, vsh::ShaderStage stage)
        {
            return shaderIdHash ^ (static_cast<uint64_t>(stage) * 0x9E3779B97F4A7C15ull);
        }

        // vrf::ShaderReflection mirrors the cooker's layout one to one (shader_reflection.hpp gives
        // the reason for a mirror instead of a re-export). The assertions below enforce that
        // correspondence: a vshadersystem release that renumbers either enum fails the build here
        // instead of shifting the descriptor kinds or stage bits of loaded reflection.
        static_assert(static_cast<uint8_t>(vsh::DescriptorKind::eUniformBuffer) ==
                      static_cast<uint8_t>(DescriptorKind::UniformBuffer));
        static_assert(static_cast<uint8_t>(vsh::DescriptorKind::eAccelerationStructure) ==
                      static_cast<uint8_t>(DescriptorKind::AccelerationStructure));
        static_assert(static_cast<uint8_t>(vsh::DescriptorKind::eUnknown) ==
                      static_cast<uint8_t>(DescriptorKind::Unknown));
        static_assert(static_cast<uint8_t>(vsh::ResourceAccess::eReadWrite) ==
                      static_cast<uint8_t>(ResourceAccess::ReadWrite));
        static_assert(static_cast<uint8_t>(vsh::TextureType::eUnknown) ==
                      static_cast<uint8_t>(ReflectedTextureType::Unknown));
        static_assert(vsh::eStageVert == static_cast<uint32_t>(ShaderStageMask::Vertex));
        static_assert(vsh::eStageComp == static_cast<uint32_t>(ShaderStageMask::Compute));
        static_assert(vsh::eStageRchit == static_cast<uint32_t>(ShaderStageMask::ClosestHit));
        static_assert(vsh::eStageDomain == static_cast<uint32_t>(ShaderStageMask::TessEval));

        static_assert(static_cast<uint8_t>(vsh::ParamType::eFloat) == static_cast<uint8_t>(ReflectedParamType::Float));
        static_assert(static_cast<uint8_t>(vsh::ParamType::eVec2) == static_cast<uint8_t>(ReflectedParamType::Vec2));
        static_assert(static_cast<uint8_t>(vsh::ParamType::eVec3) == static_cast<uint8_t>(ReflectedParamType::Vec3));
        static_assert(static_cast<uint8_t>(vsh::ParamType::eVec4) == static_cast<uint8_t>(ReflectedParamType::Vec4));
        static_assert(static_cast<uint8_t>(vsh::ParamType::eInt) == static_cast<uint8_t>(ReflectedParamType::Int));
        static_assert(static_cast<uint8_t>(vsh::ParamType::eUInt) == static_cast<uint8_t>(ReflectedParamType::UInt));
        static_assert(static_cast<uint8_t>(vsh::ParamType::eBool) == static_cast<uint8_t>(ReflectedParamType::Bool));
        static_assert(static_cast<uint8_t>(vsh::ParamType::eMat3) == static_cast<uint8_t>(ReflectedParamType::Mat3));
        static_assert(static_cast<uint8_t>(vsh::ParamType::eMat4) == static_cast<uint8_t>(ReflectedParamType::Mat4));
        static_assert(static_cast<uint8_t>(vsh::CompareOp::eNever) == static_cast<uint8_t>(ReflectedCompareOp::Never));
        static_assert(static_cast<uint8_t>(vsh::CompareOp::eLess) == static_cast<uint8_t>(ReflectedCompareOp::Less));
        static_assert(static_cast<uint8_t>(vsh::CompareOp::eEqual) == static_cast<uint8_t>(ReflectedCompareOp::Equal));
        static_assert(static_cast<uint8_t>(vsh::CompareOp::eLessOrEqual) ==
                      static_cast<uint8_t>(ReflectedCompareOp::LessOrEqual));
        static_assert(static_cast<uint8_t>(vsh::CompareOp::eGreater) ==
                      static_cast<uint8_t>(ReflectedCompareOp::Greater));
        static_assert(static_cast<uint8_t>(vsh::CompareOp::eNotEqual) ==
                      static_cast<uint8_t>(ReflectedCompareOp::NotEqual));
        static_assert(static_cast<uint8_t>(vsh::CompareOp::eGreaterOrEqual) ==
                      static_cast<uint8_t>(ReflectedCompareOp::GreaterOrEqual));
        static_assert(static_cast<uint8_t>(vsh::CompareOp::eAlways) ==
                      static_cast<uint8_t>(ReflectedCompareOp::Always));
        static_assert(static_cast<uint8_t>(vsh::CullMode::eNone) == static_cast<uint8_t>(ReflectedCullMode::None));
        static_assert(static_cast<uint8_t>(vsh::CullMode::eBack) == static_cast<uint8_t>(ReflectedCullMode::Back));
        static_assert(static_cast<uint8_t>(vsh::CullMode::eFront) == static_cast<uint8_t>(ReflectedCullMode::Front));
        static_assert(static_cast<uint8_t>(vsh::BlendFactor::eZero) ==
                      static_cast<uint8_t>(ReflectedBlendFactor::Zero));
        static_assert(static_cast<uint8_t>(vsh::BlendFactor::eOne) == static_cast<uint8_t>(ReflectedBlendFactor::One));
        static_assert(static_cast<uint8_t>(vsh::BlendFactor::eSrcColor) ==
                      static_cast<uint8_t>(ReflectedBlendFactor::SrcColor));
        static_assert(static_cast<uint8_t>(vsh::BlendFactor::eOneMinusSrcColor) ==
                      static_cast<uint8_t>(ReflectedBlendFactor::OneMinusSrcColor));
        static_assert(static_cast<uint8_t>(vsh::BlendFactor::eDstColor) ==
                      static_cast<uint8_t>(ReflectedBlendFactor::DstColor));
        static_assert(static_cast<uint8_t>(vsh::BlendFactor::eOneMinusDstColor) ==
                      static_cast<uint8_t>(ReflectedBlendFactor::OneMinusDstColor));
        static_assert(static_cast<uint8_t>(vsh::BlendFactor::eSrcAlpha) ==
                      static_cast<uint8_t>(ReflectedBlendFactor::SrcAlpha));
        static_assert(static_cast<uint8_t>(vsh::BlendFactor::eOneMinusSrcAlpha) ==
                      static_cast<uint8_t>(ReflectedBlendFactor::OneMinusSrcAlpha));
        static_assert(static_cast<uint8_t>(vsh::BlendFactor::eDstAlpha) ==
                      static_cast<uint8_t>(ReflectedBlendFactor::DstAlpha));
        static_assert(static_cast<uint8_t>(vsh::BlendFactor::eOneMinusDstAlpha) ==
                      static_cast<uint8_t>(ReflectedBlendFactor::OneMinusDstAlpha));
        static_assert(static_cast<uint8_t>(vsh::BlendOp::eAdd) == static_cast<uint8_t>(ReflectedBlendOp::Add));
        static_assert(static_cast<uint8_t>(vsh::BlendOp::eSubtract) ==
                      static_cast<uint8_t>(ReflectedBlendOp::Subtract));
        static_assert(static_cast<uint8_t>(vsh::BlendOp::eReverseSubtract) ==
                      static_cast<uint8_t>(ReflectedBlendOp::ReverseSubtract));
        static_assert(static_cast<uint8_t>(vsh::BlendOp::eMin) == static_cast<uint8_t>(ReflectedBlendOp::Min));
        static_assert(static_cast<uint8_t>(vsh::BlendOp::eMax) == static_cast<uint8_t>(ReflectedBlendOp::Max));

        ShaderReflection MirrorReflection(const vsh::ShaderBinary& binary)
        {
            const auto&      src = binary.reflection;
            ShaderReflection out;
            out.descriptors.reserve(src.descriptors.size());
            for (const vsh::DescriptorBinding& d : src.descriptors)
                out.descriptors.push_back({.name         = d.name,
                                           .set          = d.set,
                                           .binding      = d.binding,
                                           .count        = d.count,
                                           .kind         = static_cast<DescriptorKind>(d.kind),
                                           .access       = static_cast<ResourceAccess>(d.access),
                                           .stageFlags   = static_cast<ShaderStageMask>(d.stageFlags),
                                           .runtimeSized = d.runtimeSized,
                                           .textureType  = static_cast<ReflectedTextureType>(d.textureType)});

            out.blocks.reserve(src.blocks.size());
            for (const vsh::BlockLayout& b : src.blocks)
            {
                ReflectedBlock block {.name         = b.name,
                                      .set          = b.set,
                                      .binding      = b.binding,
                                      .size         = b.size,
                                      .pushConstant = b.isPushConstant,
                                      .stageFlags   = static_cast<ShaderStageMask>(b.stageFlags),
                                      .members      = {}};
                block.members.reserve(b.members.size());
                for (const vsh::BlockMember& m : b.members)
                    block.members.push_back({.name = m.name, .offset = m.offset, .size = m.size});
                out.blocks.push_back(std::move(block));
            }

            out.hasLocalSize = src.hasLocalSize;
            out.localSize[0] = src.localSizeX;
            out.localSize[1] = src.localSizeY;
            out.localSize[2] = src.localSizeZ;

            out.vertexInputs.reserve(src.vertexInputs.size());
            for (const auto& input : src.vertexInputs)
                out.vertexInputs.push_back({.name     = input.name,
                                            .semantic = input.semantic,
                                            .location = input.location,
                                            .type     = static_cast<ReflectedParamType>(input.type)});

            const auto& state = binary.materialDesc.renderState;
            out.renderState   = {
                  .depthTest       = state.depthTest,
                  .depthWrite      = state.depthWrite,
                  .depthFunc       = static_cast<ReflectedCompareOp>(state.depthFunc),
                  .cull            = static_cast<ReflectedCullMode>(state.cull),
                  .blendEnable     = state.blendEnable,
                  .srcColor        = static_cast<ReflectedBlendFactor>(state.srcColor),
                  .dstColor        = static_cast<ReflectedBlendFactor>(state.dstColor),
                  .colorOp         = static_cast<ReflectedBlendOp>(state.colorOp),
                  .srcAlpha        = static_cast<ReflectedBlendFactor>(state.srcAlpha),
                  .dstAlpha        = static_cast<ReflectedBlendFactor>(state.dstAlpha),
                  .alphaOp         = static_cast<ReflectedBlendOp>(state.alphaOp),
                  .colorMask       = state.colorMask,
                  .alphaToCoverage = state.alphaToCoverage,
                  .depthBiasFactor = state.depthBiasFactor,
                  .depthBiasUnits  = state.depthBiasUnits,
            };
            return out;
        }
    } // namespace

    struct ShaderLibrary::Impl
    {
        // Decoded variants; the bytecode is stored here for the lifetime of the library.
        std::vector<vsh::ShaderBinary> binaries;
        // Framework-side mirror of each entry's reflection, index-aligned with `binaries`, one
        // entry per variant. It is converted once at load, so that Resolve is a lookup, and stored
        // separately instead of exposing vsh::ShaderReflection&, which keeps vshadersystem inside
        // this file. Format v1.2.0 files can repeat the base table in all variants of a shader; see
        // the contract on ResolvedShader::reflection.
        std::vector<ShaderReflection> reflections;
        // variantHash -> index into `binaries`.
        std::unordered_map<uint64_t, size_t> byVariantHash;
        // (shaderIdHash, stage) -> the names of the shader's declared permute keywords. Only
        // permute keywords participate in the variant hash; runtime and spec keywords are excluded.
        std::unordered_map<uint64_t, std::vector<std::string>> permuteKeywords;
    };

    std::vector<ShaderKeyword> ShaderKeywordsForVertexLayout(const GpuVertexLayout& layout)
    {
        // Names must match the [VshKeyword(...)] declarations in the cooked shader. Position is
        // implied (every mesh has it) and is not a keyword.
        return {
            {"VTX_HAS_NORMAL", layout.Has(VertexAttribute::Normal) ? 1u : 0u},
            {"VTX_HAS_TANGENT", layout.Has(VertexAttribute::Tangent) ? 1u : 0u},
            {"VTX_HAS_UV0", layout.Has(VertexAttribute::TexCoord0) ? 1u : 0u},
            {"VTX_HAS_COLOR", layout.Has(VertexAttribute::Color) ? 1u : 0u},
        };
    }

    ShaderLibrary::ShaderLibrary()                                    = default;
    ShaderLibrary::~ShaderLibrary()                                   = default;
    ShaderLibrary::ShaderLibrary(ShaderLibrary&&) noexcept            = default;
    ShaderLibrary& ShaderLibrary::operator=(ShaderLibrary&&) noexcept = default;

    Expected<ShaderLibrary> ShaderLibrary::LoadFromMemory(const void* data, size_t size)
    {
        if (data == nullptr || size == 0)
            return MakeError(VriResult_InvalidArgument, "ShaderLibrary::LoadFromMemory: empty data");

        const auto*                bytes = static_cast<const uint8_t*>(data);
        const std::vector<uint8_t> buffer(bytes, bytes + size);

        vsh::Result<vsh::v1::Library> lib = vsh::v1::read_library(buffer);
        if (!lib.isOk())
            return MakeError(VriResult_Failure, "ShaderLibrary: read_library failed: " + lib.error().message);

        auto impl = std::make_unique<Impl>();
        // Both vectors are reserved to their final size: Resolve returns pointers into them, and a
        // reallocation during loading would invalidate pointers into them.
        impl->binaries.reserve(lib.value().entries.size());
        impl->reflections.reserve(lib.value().entries.size());
        for (const vsh::v1::LibraryEntry& entry : lib.value().entries)
        {
            vsh::Result<vsh::ShaderBinary> bin = vsh::v1::read_binary(entry.blob);
            if (!bin.isOk())
                return MakeError(VriResult_Failure, "ShaderLibrary: read_binary failed: " + bin.error().message);

            const size_t index = impl->binaries.size();
            impl->binaries.push_back(std::move(bin.value()));
            const vsh::ShaderBinary& stored = impl->binaries[index];
            impl->reflections.push_back(MirrorReflection(stored));
            impl->byVariantHash.emplace(entry.variantHash, index);

            const uint64_t key = ShaderStageKey(stored.shaderIdHash, entry.stage);
            if (impl->permuteKeywords.find(key) == impl->permuteKeywords.end())
            {
                std::vector<std::string> names;
                for (const vsh::KeywordDecl& kw : stored.keywords)
                    if (kw.dispatch == vsh::KeywordDispatch::ePermutation)
                        names.push_back(kw.name);
                impl->permuteKeywords.emplace(key, std::move(names));
            }
        }

        ShaderLibrary out;
        out.m_impl = std::move(impl);
        return out;
    }

    Expected<ShaderLibrary> ShaderLibrary::LoadFromFile(const std::string& path)
    {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file)
            return MakeError(VriResult_Failure, "ShaderLibrary::LoadFromFile: cannot open " + path);

        const auto size = static_cast<size_t>(file.tellg());
        file.seekg(0, std::ios::beg);
        std::vector<char> data(size);
        if (!file.read(data.data(), static_cast<std::streamsize>(size)))
            return MakeError(VriResult_Failure, "ShaderLibrary::LoadFromFile: read failed for " + path);

        return LoadFromMemory(data.data(), data.size());
    }

    Expected<ResolvedShader> ShaderLibrary::Resolve(std::string_view                  shaderId,
                                                    ShaderStage                       stage,
                                                    const std::vector<ShaderKeyword>& keywords) const
    {
        auto result = ResolveHash(vsh::shader_id_hash(shaderId), stage, keywords);
        if (!result)
            result.error().message += ": " + std::string(shaderId);
        else
            result->debugName.replace(0, result->debugName.find(':'), shaderId);
        return result;
    }

    Expected<ResolvedShader> ShaderLibrary::ResolveHash(uint64_t                          shaderIdHash,
                                                        ShaderStage                       stage,
                                                        const std::vector<ShaderKeyword>& keywords) const
    {
        if (!m_impl)
            return MakeError(VriResult_Failure, "ShaderLibrary::Resolve: library not loaded");

        auto vshStage = ToVshStage(stage);
        if (!vshStage)
            return std::unexpected(vshStage.error());

        const uint64_t key = ShaderStageKey(shaderIdHash, *vshStage);

        const auto declaredIt = m_impl->permuteKeywords.find(key);
        if (declaredIt == m_impl->permuteKeywords.end())
            return MakeError(VriResult_Failure,
                             "ShaderLibrary::Resolve: no such shader/stage in library (ID hash " +
                                 std::to_string(shaderIdHash) + ")");

        // Build the variant key from exactly the declared permute keywords, taking each value from
        // the supplied set (default 0). The order is irrelevant because VariantKey::build sorts
        // internally.
        vsh::VariantKey vk;
        vk.setShaderIdHash(shaderIdHash);
        vk.setStage(*vshStage);
        // The same loop determines whether this is the base variant, that is, whether every
        // declared permute keyword is 0 (see ResolvedShader::isBaseVariant).
        bool isBase = true;
        for (const std::string& name : declaredIt->second)
        {
            uint32_t value = 0;
            for (const ShaderKeyword& provided : keywords)
                if (provided.name == name)
                {
                    value = provided.value;
                    break;
                }
            isBase = isBase && value == 0;
            vk.set(name, value);
        }

        const uint64_t variantHash = vk.build();
        const auto     hit         = m_impl->byVariantHash.find(variantHash);
        if (hit == m_impl->byVariantHash.end())
            return MakeError(VriResult_Failure,
                             "ShaderLibrary::Resolve: no variant for the requested keyword set (ID hash " +
                                 std::to_string(shaderIdHash) + ")");

        const vsh::ShaderBinary& bin = m_impl->binaries[hit->second];
        ResolvedShader           out;
        out.spirv      = bin.spirv.empty() ? nullptr : bin.spirv.data();
        out.spirvSize  = bin.spirv.size() * sizeof(uint32_t);
        out.wgsl       = bin.wgsl.empty() ? nullptr : bin.wgsl.data();
        out.wgslSize   = bin.wgsl.size();
        out.dxbc       = bin.dxbc.empty() ? nullptr : bin.dxbc.data();
        out.dxbcSize   = bin.dxbc.size();
        out.dxil       = bin.dxil.empty() ? nullptr : bin.dxil.data();
        out.dxilSize   = bin.dxil.size();
        out.entryPoint = bin.entryPointName;
        out.debugName = std::to_string(bin.shaderIdHash) + ":" + out.entryPoint + "#" + std::to_string(bin.variantHash);
        out.reflection    = &m_impl->reflections[hit->second];
        out.isBaseVariant = isBase;
        return out;
    }
} // namespace vrf
