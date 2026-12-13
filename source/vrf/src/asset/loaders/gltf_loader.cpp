#include "vrf/asset/loaders/gltf_loader.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

#include "asset/derived_cache.hpp"
#include "vrf/core/log.hpp"

// The single STB_IMAGE_IMPLEMENTATION is in image_loader.cpp. tinygltf is configured not to
// include stb_image itself but still to use it through the declarations included here, so
// the library contains exactly one stb implementation.
#define TINYGLTF_IMPLEMENTATION
#define TINYGLTF_NO_STB_IMAGE_WRITE
#define TINYGLTF_NO_INCLUDE_STB_IMAGE
#if defined(VRF_ENABLE_DRACO)
// With this macro defined and Draco linked, tinygltf decodes KHR_draco_mesh_compression
// into ordinary accessors.
#define TINYGLTF_ENABLE_DRACO
#endif
#include <stb_image.h>
#include <tiny_gltf.h>

namespace vrf
{
    namespace
    {
        // Box-filter a mip-0 RGBA8 image (in `tex.data`) into a full mip chain, rewriting
        // `tex.data`, `subresources` and `mipLevels` in place. glTF PNG/JPG textures arrive with a
        // single mip level, so minification aliases, and a rasterizer and a ray tracer sampling the
        // same high-frequency texture at distance read different texels. A shared mip chain gives
        // both the same averaged minification (hardware LOD for rasterization, SampleGrad for ray
        // tracing). The 2x2 average is computed on raw bytes without sRGB decoding; both paths use
        // identical mips, so the small gamma error does not cause a mismatch between them.
        void GenerateMipChain(Texture& tex)
        {
            if (tex.width == 0 || tex.height == 0 || tex.data.empty() || tex.compressed)
                return;
            const uint32_t mipCount =
                1u + static_cast<uint32_t>(std::floor(std::log2(static_cast<float>(std::max(tex.width, tex.height)))));
            if (mipCount <= 1)
                return;

            std::vector<uint8_t>            out;
            std::vector<TextureSubresource> subs;
            out.reserve(tex.data.size() * 4 / 3 + 16);

            // Mip level 0 is copied unchanged from the incoming image.
            uint32_t w = tex.width, h = tex.height;
            out.insert(out.end(), tex.data.begin(), tex.data.begin() + static_cast<size_t>(w) * h * 4);
            subs.push_back({0, 0, 0, static_cast<uint64_t>(w) * h * 4, w, h, 0});

            uint64_t prevOff = 0;
            uint32_t pw = w, ph = h;
            for (uint32_t mip = 1; mip < mipCount; ++mip)
            {
                const uint32_t nw   = std::max(1u, pw / 2);
                const uint32_t nh   = std::max(1u, ph / 2);
                const uint64_t nOff = out.size();
                out.resize(out.size() + static_cast<size_t>(nw) * nh * 4);
                for (uint32_t y = 0; y < nh; ++y)
                    for (uint32_t x = 0; x < nw; ++x)
                    {
                        const uint32_t x0 = std::min(x * 2u, pw - 1), x1 = std::min(x * 2u + 1u, pw - 1);
                        const uint32_t y0 = std::min(y * 2u, ph - 1), y1 = std::min(y * 2u + 1u, ph - 1);
                        for (int c = 0; c < 4; ++c)
                        {
                            const uint32_t s = out[prevOff + (static_cast<uint64_t>(y0) * pw + x0) * 4 + c] +
                                               out[prevOff + (static_cast<uint64_t>(y0) * pw + x1) * 4 + c] +
                                               out[prevOff + (static_cast<uint64_t>(y1) * pw + x0) * 4 + c] +
                                               out[prevOff + (static_cast<uint64_t>(y1) * pw + x1) * 4 + c];
                            out[nOff + (static_cast<uint64_t>(y) * nw + x) * 4 + c] = static_cast<uint8_t>((s + 2) / 4);
                        }
                    }
                subs.push_back({mip, 0, nOff, static_cast<uint64_t>(nw) * nh * 4, nw, nh, 0});
                prevOff = nOff;
                pw      = nw;
                ph      = nh;
            }

            tex.data         = std::move(out);
            tex.subresources = std::move(subs);
            tex.mipLevels    = mipCount;
        }

        Texture TextureFromImage(tinygltf::Image& image)
        {
            Texture texture;
            texture.name        = image.name;
            texture.width       = static_cast<uint32_t>(image.width);
            texture.height      = static_cast<uint32_t>(image.height);
            texture.depth       = 1;
            texture.mipLevels   = 1;
            texture.arrayLayers = 1;
            texture.format      = VriFormat_RGBA8_UNORM;
            texture.fileFormat  = TextureFileFormat::Unknown;

            if (!image.image.empty() && image.width > 0 && image.height > 0)
            {
                const size_t pixelCount = static_cast<size_t>(image.width) * image.height;
                texture.data.resize(pixelCount * 4);
                if (image.component == 4)
                {
                    std::memcpy(texture.data.data(), image.image.data(), pixelCount * 4);
                }
                else
                {
                    const int comp = image.component;
                    for (size_t i = 0; i < pixelCount; ++i)
                    {
                        const unsigned char r   = image.image[i * comp + 0];
                        const unsigned char g   = comp > 1 ? image.image[i * comp + 1] : r;
                        const unsigned char b   = comp > 2 ? image.image[i * comp + 2] : r;
                        texture.data[i * 4 + 0] = r;
                        texture.data[i * 4 + 1] = g;
                        texture.data[i * 4 + 2] = b;
                        texture.data[i * 4 + 3] = 255;
                    }
                }
                // Release tinygltf's decoded copy before allocating mips and encoded data.
                std::vector<unsigned char>().swap(image.image);
                GenerateMipChain(texture); // same mip chain for rasterization and ray tracing
            }
            return texture;
        }

        // Decode one accessor component to float. Normalized integers map to [0, 1] or [-1, 1].
        float DecodeComponent(const unsigned char* comp, int compType, bool normalized)
        {
            float value = 0.0f;
            switch (compType)
            {
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                    std::memcpy(&value, comp, sizeof(float));
                    break;
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
                    value = normalized ? (*comp) / 255.0f : static_cast<float>(*comp);
                    break;
                case TINYGLTF_COMPONENT_TYPE_BYTE: {
                    const int8_t v = static_cast<int8_t>(*comp);
                    value          = normalized ? v / 127.0f : static_cast<float>(v);
                    break;
                }
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: {
                    uint16_t v = 0;
                    std::memcpy(&v, comp, sizeof(v));
                    value = normalized ? v / 65535.0f : static_cast<float>(v);
                    break;
                }
                case TINYGLTF_COMPONENT_TYPE_SHORT: {
                    int16_t v = 0;
                    std::memcpy(&v, comp, sizeof(v));
                    value = normalized ? v / 32767.0f : static_cast<float>(v);
                    break;
                }
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT: {
                    uint32_t v = 0;
                    std::memcpy(&v, comp, sizeof(v));
                    value = static_cast<float>(v);
                    break;
                }
                default:
                    break;
            }
            return value;
        }

        // Read the dense data of a vertex-attribute accessor into a flat float array; returns the
        // component count per element (2/3/4). Handles float and normalized integer component
        // types and interleaved byte strides. Sparse substitution is applied by the caller.
        int ReadAccessorDense(const tinygltf::Model& model, int accessorIndex, std::vector<float>& out)
        {
            out.clear();
            if (accessorIndex < 0 || accessorIndex >= static_cast<int>(model.accessors.size()))
                return 0;
            const tinygltf::Accessor& accessor = model.accessors[accessorIndex];
            const int                 comps    = tinygltf::GetNumComponentsInType(static_cast<uint32_t>(accessor.type));
            // An accessor without a bufferView is valid glTF and reads as zeros; indexing
            // bufferViews[-1] would be out of bounds.
            if (accessor.bufferView < 0 || accessor.bufferView >= static_cast<int>(model.bufferViews.size()))
            {
                out.assign(accessor.count * static_cast<size_t>(comps), 0.0f);
                return comps;
            }
            const tinygltf::BufferView& view = model.bufferViews[accessor.bufferView];
            if (view.buffer < 0 || view.buffer >= static_cast<int>(model.buffers.size()))
                return 0;
            const tinygltf::Buffer& buffer = model.buffers[view.buffer];

            const int    compType = accessor.componentType;
            const size_t compSize =
                static_cast<size_t>(tinygltf::GetComponentSizeInBytes(static_cast<uint32_t>(compType)));
            const size_t stride     = static_cast<size_t>(accessor.ByteStride(view));
            const size_t baseOffset = view.byteOffset + accessor.byteOffset;
            // Bounds-check the last byte the loop reads; return if the accessor overruns the
            // buffer.
            if (accessor.count > 0 && stride > 0)
            {
                const size_t lastByte =
                    baseOffset + (accessor.count - 1) * stride + static_cast<size_t>(comps - 1) * compSize + compSize;
                if (lastByte > buffer.data.size())
                {
                    out.assign(accessor.count * static_cast<size_t>(comps), 0.0f);
                    return comps;
                }
            }
            const unsigned char* base = buffer.data.data() + baseOffset;

            out.resize(accessor.count * static_cast<size_t>(comps));
            for (size_t i = 0; i < accessor.count; ++i)
            {
                const unsigned char* element = base + i * stride;
                for (int c = 0; c < comps; ++c)
                {
                    const unsigned char* comp  = element + static_cast<size_t>(c) * compSize;
                    const float          value = DecodeComponent(comp, compType, accessor.normalized);
                    out[i * static_cast<size_t>(comps) + static_cast<size_t>(c)] = value;
                }
            }
            return comps;
        }

        // Byte range [offset, offset + size) of a buffer view, or nullptr if it is out of bounds.
        const unsigned char* ViewBytes(const tinygltf::Model& model, int viewIndex, size_t offset, size_t size)
        {
            if (viewIndex < 0 || viewIndex >= static_cast<int>(model.bufferViews.size()))
                return nullptr;
            const tinygltf::BufferView& view = model.bufferViews[viewIndex];
            if (view.buffer < 0 || view.buffer >= static_cast<int>(model.buffers.size()))
                return nullptr;
            const tinygltf::Buffer& buffer = model.buffers[view.buffer];
            const size_t            begin  = view.byteOffset + offset;
            if (begin > buffer.data.size() || size > buffer.data.size() - begin)
                return nullptr;
            return buffer.data.data() + begin;
        }

        // Read a vertex-attribute accessor into a flat float array; returns the component count
        // per element (2/3/4). For a sparse accessor the listed elements replace the dense data
        // (or zeros when the accessor has no bufferView). Sparse data is tightly packed.
        int ReadAccessorFloats(const tinygltf::Model& model, int accessorIndex, std::vector<float>& out)
        {
            const int comps = ReadAccessorDense(model, accessorIndex, out);
            if (comps <= 0)
                return comps;
            const tinygltf::Accessor& accessor = model.accessors[accessorIndex];
            if (!accessor.sparse.isSparse || accessor.sparse.count <= 0)
                return comps;

            const size_t count     = static_cast<size_t>(accessor.sparse.count);
            const int    indexType = accessor.sparse.indices.componentType;
            const size_t indexSize =
                static_cast<size_t>(tinygltf::GetComponentSizeInBytes(static_cast<uint32_t>(indexType)));
            const int    compType = accessor.componentType;
            const size_t compSize =
                static_cast<size_t>(tinygltf::GetComponentSizeInBytes(static_cast<uint32_t>(compType)));
            const size_t elementSize = static_cast<size_t>(comps) * compSize;

            const unsigned char* indices = ViewBytes(model,
                                                     accessor.sparse.indices.bufferView,
                                                     static_cast<size_t>(accessor.sparse.indices.byteOffset),
                                                     count * indexSize);
            const unsigned char* values  = ViewBytes(model,
                                                     accessor.sparse.values.bufferView,
                                                     static_cast<size_t>(accessor.sparse.values.byteOffset),
                                                     count * elementSize);
            if (indices == nullptr || values == nullptr || indexSize == 0 || indexSize > 4)
                return comps;

            for (size_t i = 0; i < count; ++i)
            {
                uint32_t element = 0;
                std::memcpy(&element, indices + i * indexSize, indexSize); // little-endian, as glTF
                if (element >= accessor.count)
                    continue;
                for (int c = 0; c < comps; ++c)
                {
                    const unsigned char* comp = values + i * elementSize + static_cast<size_t>(c) * compSize;
                    out[element * static_cast<size_t>(comps) + static_cast<size_t>(c)] =
                        DecodeComponent(comp, compType, accessor.normalized);
                }
            }
            return comps;
        }

        void ReadIndices(const tinygltf::Model& model, int accessorIndex, std::vector<uint32_t>& out)
        {
            out.clear();
            if (accessorIndex < 0 || accessorIndex >= static_cast<int>(model.accessors.size()))
                return;
            const tinygltf::Accessor& accessor = model.accessors[accessorIndex];
            if (accessor.bufferView < 0 || accessor.bufferView >= static_cast<int>(model.bufferViews.size()))
                return;
            const tinygltf::BufferView& view = model.bufferViews[accessor.bufferView];
            if (view.buffer < 0 || view.buffer >= static_cast<int>(model.buffers.size()))
                return;
            const tinygltf::Buffer& buffer     = model.buffers[view.buffer];
            const size_t            stride     = static_cast<size_t>(accessor.ByteStride(view));
            const size_t            baseOffset = view.byteOffset + accessor.byteOffset;
            const size_t            compSize =
                static_cast<size_t>(tinygltf::GetComponentSizeInBytes(static_cast<uint32_t>(accessor.componentType)));
            if (accessor.count > 0 && stride > 0 &&
                baseOffset + (accessor.count - 1) * stride + compSize > buffer.data.size())
                return; // accessor overruns the buffer
            const unsigned char* base = buffer.data.data() + baseOffset;

            out.resize(accessor.count);
            for (size_t i = 0; i < accessor.count; ++i)
            {
                const unsigned char* comp = base + i * stride;
                switch (accessor.componentType)
                {
                    case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
                        out[i] = *comp;
                        break;
                    case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: {
                        uint16_t v = 0;
                        std::memcpy(&v, comp, sizeof(v));
                        out[i] = v;
                        break;
                    }
                    case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT: {
                        uint32_t v = 0;
                        std::memcpy(&v, comp, sizeof(v));
                        out[i] = v;
                        break;
                    }
                    default:
                        out[i] = 0;
                        break;
                }
            }
        }

        int TextureImageIndex(const tinygltf::Model& model, int textureIndex)
        {
            if (textureIndex < 0 || textureIndex >= static_cast<int>(model.textures.size()))
                return -1;
            return model.textures[textureIndex].source;
        }

        // Local transform of a glTF node: either an explicit column-major 4x4 matrix or the
        // T * R * S composition. A node has one or the other, never both.
        glm::mat4 NodeLocalMatrix(const tinygltf::Node& node)
        {
            if (node.matrix.size() == 16)
            {
                glm::mat4 m(1.0f);
                for (int col = 0; col < 4; ++col)
                    for (int row = 0; row < 4; ++row)
                        m[col][row] = static_cast<float>(node.matrix[static_cast<size_t>(col) * 4 + row]);
                return m;
            }
            glm::mat4 m(1.0f);
            if (node.translation.size() == 3)
                m = glm::translate(m,
                                   glm::vec3(static_cast<float>(node.translation[0]),
                                             static_cast<float>(node.translation[1]),
                                             static_cast<float>(node.translation[2])));
            if (node.rotation.size() == 4) // glTF stores the quaternion as (x, y, z, w); glm::quat is (w, x, y, z)
                m = m * glm::mat4_cast(glm::quat(static_cast<float>(node.rotation[3]),
                                                 static_cast<float>(node.rotation[0]),
                                                 static_cast<float>(node.rotation[1]),
                                                 static_cast<float>(node.rotation[2])));
            if (node.scale.size() == 3)
                m = glm::scale(m,
                               glm::vec3(static_cast<float>(node.scale[0]),
                                         static_cast<float>(node.scale[1]),
                                         static_cast<float>(node.scale[2])));
            return m;
        }

        // Flatten one glTF extension Value tree into a typed MaterialExtension (lossless for
        // scalars, vectors, strings and texture refs). A one-level object with an "index" is a
        // glTF textureInfo and becomes a TextureRef; other nested objects are skipped.
        template<class TexRefFn>
        MaterialExtension ParseGltfExtension(const tinygltf::Value& value, TexRefFn&& texRef)
        {
            MaterialExtension ext;
            if (!value.IsObject())
                return ext;
            for (const std::string& key : value.Keys())
            {
                const tinygltf::Value& v = value.Get(key);
                if (v.IsBool())
                    ext.Set(key, v.Get<bool>());
                else if (v.IsNumber())
                    ext.Set(key, static_cast<float>(v.GetNumberAsDouble()));
                else if (v.IsString())
                    ext.Set(key, v.Get<std::string>());
                else if (v.IsArray())
                {
                    const int  n   = static_cast<int>(v.ArrayLen());
                    const auto num = [&](int i) { return static_cast<float>(v.Get(i).GetNumberAsDouble()); };
                    if (n == 2)
                        ext.Set(key, Vec2(num(0), num(1)));
                    else if (n == 3)
                        ext.Set(key, Vec3(num(0), num(1), num(2)));
                    else if (n == 4)
                        ext.Set(key, Vec4(num(0), num(1), num(2), num(3)));
                }
                else if (v.IsObject() && v.Has("index") && v.Get("index").IsNumber())
                {
                    ext.Set(key, texRef(v.Get("index").GetNumberAsInt()));
                }
            }
            return ext;
        }

        MaterialFeature FeatureForExtension(const std::string& name)
        {
            if (name == ext_name::Clearcoat)
                return MaterialFeature::Clearcoat;
            if (name == ext_name::Transmission)
                return MaterialFeature::Transmission;
            if (name == ext_name::Volume)
                return MaterialFeature::Volume;
            if (name == ext_name::Sheen)
                return MaterialFeature::Sheen;
            if (name == ext_name::Specular)
                return MaterialFeature::Specular;
            if (name == ext_name::Ior)
                return MaterialFeature::Ior;
            if (name == ext_name::Iridescence)
                return MaterialFeature::Iridescence;
            if (name == ext_name::Anisotropy)
                return MaterialFeature::Anisotropy;
            if (name == ext_name::EmissiveStrength)
                return MaterialFeature::EmissiveStrength;
            return MaterialFeature::None;
        }
    } // namespace

    static Expected<void>
    LoadGltfImpl(std::string_view path, Mesh& out, const GltfImportOptions& options, detail::DerivedCache* cache)
    {
        const std::string filePath(path);

        tinygltf::Model    model;
        tinygltf::TinyGLTF loader;
        std::string        err;
        std::string        warn;

        if (!options.loadTextures)
        {
            loader.SetImageLoader(
                [](tinygltf::Image*, int, std::string*, std::string*, int, int, const unsigned char*, int, void*) {
                    return true;
                },
                nullptr);
        }
        else if (cache)
        {
            loader.SetImageLoader(
                [](tinygltf::Image*     image,
                   int                  index,
                   std::string*         err,
                   std::string*         warn,
                   int                  width,
                   int                  height,
                   const unsigned char* bytes,
                   int                  size,
                   void*                context) {
                    auto& cache = *static_cast<detail::DerivedCache*>(context);
                    if (index < 0 || size < 0)
                        return false;
                    cache.imageKeys.resize(static_cast<size_t>(index) + 1);
                    cache.images.resize(static_cast<size_t>(index) + 1);
                    auto& key = cache.imageKeys[index];
                    key       = cache.ImageKey({bytes, static_cast<size_t>(size)});
                    auto hit  = cache.ReadTexture(key);
                    if (hit && (!width || hit->width == static_cast<uint32_t>(width)) &&
                        (!height || hit->height == static_cast<uint32_t>(height)))
                    {
                        image->width        = static_cast<int>(hit->width);
                        image->height       = static_cast<int>(hit->height);
                        image->component    = 4;
                        image->bits         = 8;
                        image->pixel_type   = TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE;
                        cache.images[index] = std::move(hit);
                        if (cache.stats)
                            ++cache.stats->textureHits;
                        return true;
                    }
                    if (cache.stats)
                        ++cache.stats->textureMisses;
                    if (!tinygltf::LoadImageData(image, index, err, warn, width, height, bytes, size, nullptr))
                        return false;
                    // Bake while parsing this image, then release its decoded pixels. Retaining
                    // every decoded RGBA image until the end can exhaust memory before encoding.
                    auto texture = TextureFromImage(*image);
                    cache.FinishTexture(key, texture);
                    cache.images[index] = std::move(texture);
                    return true;
                },
                cache);
        }

        const bool isBinary = filePath.size() >= 4 && filePath.compare(filePath.size() - 4, 4, ".glb") == 0;
        const bool ok       = isBinary ? loader.LoadBinaryFromFile(&model, &err, &warn, filePath) :
                                         loader.LoadASCIIFromFile(&model, &err, &warn, filePath);
        if (!warn.empty())
            LogWarning("LoadGltf: {}", warn);
        if (!ok)
            return MakeError("LoadGltf failed: " + (err.empty() ? std::string("unknown error") : err));

        out      = Mesh {};
        out.name = filePath;

#if !defined(VRF_ENABLE_DRACO)
        // Fail on required extensions that are not supported instead of producing invalid data.
        // KHR_draco_mesh_compression stores geometry Draco-encoded with no plain bufferView;
        // decoding needs the Draco library (the vrf_loader_draco option enables it, after which
        // tinygltf decodes the geometry into ordinary accessors).
        for (const std::string& required : model.extensionsRequired)
        {
            if (required == "KHR_draco_mesh_compression")
                return MakeError(VriResult_Unsupported,
                                 "LoadGltf",
                                 "Draco-compressed geometry (KHR_draco_mesh_compression) is not supported "
                                 "(enable the vrf_loader_draco option)");
        }
#endif

        // ---- textures (decoded by tinygltf into image.image) ----
        if (options.loadTextures)
        {
            out.textures.reserve(model.images.size());
            for (size_t imageIndex = 0; imageIndex < model.images.size(); ++imageIndex)
            {
                auto& image = model.images[imageIndex];
                if (cache && imageIndex < cache->images.size() && cache->images[imageIndex])
                {
                    auto texture = std::move(*cache->images[imageIndex]);
                    texture.name = image.name;
                    out.textures.push_back(std::move(texture));
                    continue;
                }
                auto texture = TextureFromImage(image);
                out.textures.push_back(std::move(texture));
            }
        }

        // ---- materials (routed to the shading model the glTF describes) ----
        out.materials.reserve(model.materials.size());
        for (const tinygltf::Material& gm : model.materials)
        {
            Material material;
            material.name        = gm.name;
            material.doubleSided = gm.doubleSided;
            material.alphaCutoff = static_cast<float>(gm.alphaCutoff);
            if (gm.alphaMode == "MASK")
                material.alphaMode = AlphaMode::Mask;
            else if (gm.alphaMode == "BLEND")
                material.alphaMode = AlphaMode::Blend;

            const auto texRef = [&](int textureIndex) -> TextureRef {
                return TextureRef {options.loadTextures ? TextureImageIndex(model, textureIndex) : -1};
            };

            const bool isUnlit   = gm.extensions.find("KHR_materials_unlit") != gm.extensions.end();
            const auto specGloss = gm.extensions.find("KHR_materials_pbrSpecularGlossiness");

            const tinygltf::PbrMetallicRoughness& pbr = gm.pbrMetallicRoughness;

            if (isUnlit)
            {
                UnlitMaterial unlit;
                unlit.color        = Vec4(static_cast<float>(pbr.baseColorFactor[0]),
                                   static_cast<float>(pbr.baseColorFactor[1]),
                                   static_cast<float>(pbr.baseColorFactor[2]),
                                   static_cast<float>(pbr.baseColorFactor[3]));
                unlit.colorTexture = texRef(pbr.baseColorTexture.index);
                material.core      = unlit;
            }
            else if (specGloss != gm.extensions.end())
            {
                const tinygltf::Value&        ext = specGloss->second;
                PbrSpecularGlossinessMaterial sg;

                const auto extVec = [](const tinygltf::Value& value, int count, glm::vec4 fallback) -> glm::vec4 {
                    if (!value.IsArray() || static_cast<int>(value.ArrayLen()) < count)
                        return fallback;
                    glm::vec4 out = fallback;
                    for (int i = 0; i < count; ++i)
                        out[i] = static_cast<float>(value.Get(i).GetNumberAsDouble());
                    return out;
                };
                const auto extTexture = [&](const char* key) -> TextureRef {
                    if (!ext.Has(key))
                        return {};
                    const tinygltf::Value& t = ext.Get(std::string(key));
                    if (!t.Has("index"))
                        return {};
                    return texRef(t.Get("index").GetNumberAsInt());
                };

                if (ext.Has("diffuseFactor"))
                    sg.diffuseFactor = extVec(ext.Get("diffuseFactor"), 4, glm::vec4(1.0f));
                if (ext.Has("specularFactor"))
                {
                    const glm::vec4 s = extVec(ext.Get("specularFactor"), 3, glm::vec4(1.0f));
                    sg.specularFactor = Vec3(s.x, s.y, s.z);
                }
                if (ext.Has("glossinessFactor"))
                    sg.glossinessFactor = static_cast<float>(ext.Get("glossinessFactor").GetNumberAsDouble());
                sg.diffuseTexture            = extTexture("diffuseTexture");
                sg.specularGlossinessTexture = extTexture("specularGlossinessTexture");
                sg.normalTexture             = texRef(gm.normalTexture.index);
                material.core                = sg;
            }
            else
            {
                PbrMetallicRoughnessMaterial mr;
                mr.baseColorFactor          = Vec4(static_cast<float>(pbr.baseColorFactor[0]),
                                          static_cast<float>(pbr.baseColorFactor[1]),
                                          static_cast<float>(pbr.baseColorFactor[2]),
                                          static_cast<float>(pbr.baseColorFactor[3]));
                mr.metallicFactor           = static_cast<float>(pbr.metallicFactor);
                mr.roughnessFactor          = static_cast<float>(pbr.roughnessFactor);
                mr.emissiveFactor           = Vec3(static_cast<float>(gm.emissiveFactor[0]),
                                         static_cast<float>(gm.emissiveFactor[1]),
                                         static_cast<float>(gm.emissiveFactor[2]));
                mr.baseColorTexture         = texRef(pbr.baseColorTexture.index);
                mr.metallicRoughnessTexture = texRef(pbr.metallicRoughnessTexture.index);
                mr.normalTexture            = texRef(gm.normalTexture.index);
                mr.occlusionTexture         = texRef(gm.occlusionTexture.index);
                mr.emissiveTexture          = texRef(gm.emissiveTexture.index);
                material.core               = mr;
            }

            // Open, lossless capture of every other glTF extension (KHR clearcoat, transmission,
            // volume, sheen, specular, ior, iridescence, anisotropy, or anything the core variant
            // does not model). Unlit and spec-gloss are already represented by the core variant.
            for (const auto& [extName, extValue] : gm.extensions)
            {
                if (extName == "KHR_materials_unlit" || extName == "KHR_materials_pbrSpecularGlossiness")
                    continue;
                material.extensions.insert_or_assign(extName, ParseGltfExtension(extValue, texRef));
                const MaterialFeature feature = FeatureForExtension(extName);
                if (feature != MaterialFeature::None)
                    material.AddFeature(feature);
            }

            out.materials.push_back(std::move(material));
        }

        // ---- attribute union across all primitives (keeps SoA arrays aligned) ----
        bool useNormal = false, useTangent = false, useTexCoord0 = false, useColor = false;
        for (const tinygltf::Mesh& gmesh : model.meshes)
            for (const tinygltf::Primitive& prim : gmesh.primitives)
            {
                useNormal    = useNormal || prim.attributes.count("NORMAL") != 0;
                useTangent   = useTangent || prim.attributes.count("TANGENT") != 0;
                useTexCoord0 = useTexCoord0 || prim.attributes.count("TEXCOORD_0") != 0;
                useColor     = useColor || prim.attributes.count("COLOR_0") != 0;
            }
        out.attributes = VertexAttribute::Position;
        if (useNormal)
            out.attributes |= VertexAttribute::Normal;
        if (useTangent)
            out.attributes |= VertexAttribute::Tangent;
        if (useTexCoord0)
            out.attributes |= VertexAttribute::TexCoord0;
        if (useColor)
            out.attributes |= VertexAttribute::Color;

        // ---- primitives, baked by node world transform ----
        // glTF places meshes through the node hierarchy, each node carrying a TRS or matrix
        // transform, so mesh vertices are in local space. The node's world transform is baked into
        // them; otherwise every submesh would sit at its own local origin. Positions are
        // transformed by the world matrix, normals by its inverse transpose and tangents by its
        // upper 3x3.
        const auto processMesh = [&](int meshIndex, const glm::mat4& world) {
            if (meshIndex < 0 || meshIndex >= static_cast<int>(model.meshes.size()))
                return;
            const glm::mat3       normalMat = glm::mat3(glm::transpose(glm::inverse(world)));
            const glm::mat3       linear    = glm::mat3(world); // tangents transform by the upper 3x3
            const tinygltf::Mesh& gmesh     = model.meshes[meshIndex];
            for (const tinygltf::Primitive& prim : gmesh.primitives)
            {
                if (prim.mode != TINYGLTF_MODE_TRIANGLES)
                    continue;
                const auto posIt = prim.attributes.find("POSITION");
                if (posIt == prim.attributes.end())
                    continue;

                std::vector<float> positions;
                ReadAccessorFloats(model, posIt->second, positions);
                const size_t   vertexCount  = positions.size() / 3;
                const uint32_t vertexOffset = out.VertexCount();
                for (size_t i = 0; i < vertexCount; ++i)
                {
                    const glm::vec4 p =
                        world * glm::vec4(positions[i * 3 + 0], positions[i * 3 + 1], positions[i * 3 + 2], 1.0f);
                    out.positions.emplace_back(p.x, p.y, p.z);
                }

                if (useNormal)
                {
                    if (const auto it = prim.attributes.find("NORMAL"); it != prim.attributes.end())
                    {
                        std::vector<float> data;
                        ReadAccessorFloats(model, it->second, data);
                        for (size_t i = 0; i < vertexCount; ++i)
                        {
                            glm::vec3   n   = normalMat * glm::vec3(data[i * 3 + 0], data[i * 3 + 1], data[i * 3 + 2]);
                            const float len = glm::length(n);
                            n               = len > 0.0f ? n / len : glm::vec3(0.0f);
                            out.normals.emplace_back(n.x, n.y, n.z);
                        }
                    }
                    else
                        out.normals.resize(out.normals.size() + vertexCount, Normal(0.0f, 0.0f, 0.0f));
                }
                if (useTangent)
                {
                    if (const auto it = prim.attributes.find("TANGENT"); it != prim.attributes.end())
                    {
                        std::vector<float> data;
                        ReadAccessorFloats(model, it->second, data);
                        for (size_t i = 0; i < vertexCount; ++i)
                        {
                            glm::vec3   t   = linear * glm::vec3(data[i * 4 + 0], data[i * 4 + 1], data[i * 4 + 2]);
                            const float len = glm::length(t);
                            t               = len > 0.0f ? t / len : glm::vec3(0.0f);
                            out.tangents.emplace_back(t.x, t.y, t.z, data[i * 4 + 3]); // handedness (w) preserved
                        }
                    }
                    else
                        out.tangents.resize(out.tangents.size() + vertexCount, Tangent(0.0f, 0.0f, 0.0f, 1.0f));
                }
                if (useTexCoord0)
                {
                    if (const auto it = prim.attributes.find("TEXCOORD_0"); it != prim.attributes.end())
                    {
                        std::vector<float> data;
                        ReadAccessorFloats(model, it->second, data);
                        for (size_t i = 0; i < vertexCount; ++i)
                            out.texCoords0.emplace_back(data[i * 2 + 0], data[i * 2 + 1]);
                    }
                    else
                        out.texCoords0.resize(out.texCoords0.size() + vertexCount, TexCoord(0.0f, 0.0f));
                }
                if (useColor)
                {
                    if (const auto it = prim.attributes.find("COLOR_0"); it != prim.attributes.end())
                    {
                        std::vector<float> data;
                        const int          comps = ReadAccessorFloats(model, it->second, data);
                        for (size_t i = 0; i < vertexCount; ++i)
                        {
                            const float a = comps == 4 ? data[i * comps + 3] : 1.0f;
                            out.colors.emplace_back(data[i * comps + 0], data[i * comps + 1], data[i * comps + 2], a);
                        }
                    }
                    else
                        out.colors.resize(out.colors.size() + vertexCount, Color(1.0f, 1.0f, 1.0f, 1.0f));
                }

                const uint32_t indexOffset = out.IndexCount();
                if (prim.indices >= 0)
                {
                    std::vector<uint32_t> indices;
                    ReadIndices(model, prim.indices, indices);
                    for (uint32_t index : indices)
                        out.indices.push_back(vertexOffset + index);
                }
                else
                {
                    for (size_t i = 0; i < vertexCount; ++i)
                        out.indices.push_back(vertexOffset + static_cast<uint32_t>(i));
                }

                SubMesh sub;
                sub.name          = gmesh.name;
                sub.vertexOffset  = 0; // shared vertex array; indices are absolute
                sub.vertexCount   = out.VertexCount();
                sub.indexOffset   = indexOffset;
                sub.indexCount    = out.IndexCount() - indexOffset;
                sub.materialIndex = prim.material;
                out.subMeshes.push_back(std::move(sub));
            }
        };

        if (model.nodes.empty())
        {
            // Without nodes, every mesh is baked at identity.
            for (int m = 0; m < static_cast<int>(model.meshes.size()); ++m)
                processMesh(m, glm::mat4(1.0f));
        }
        else
        {
            std::vector<int> roots;
            if (!model.scenes.empty())
            {
                const int sceneIndex =
                    (model.defaultScene >= 0 && model.defaultScene < static_cast<int>(model.scenes.size())) ?
                        model.defaultScene :
                        0;
                roots = model.scenes[sceneIndex].nodes;
            }
            if (roots.empty()) // no scene declared: treat every node as a root
                for (int i = 0; i < static_cast<int>(model.nodes.size()); ++i)
                    roots.push_back(i);

            // Iterative DFS accumulating world = parent * local; guard against cycles.
            std::vector<std::pair<int, glm::mat4>> stack;
            for (int r : roots)
                stack.emplace_back(r, glm::mat4(1.0f));
            std::vector<bool> visited(model.nodes.size(), false);
            while (!stack.empty())
            {
                const int       nodeIndex   = stack.back().first;
                const glm::mat4 parentWorld = stack.back().second;
                stack.pop_back();
                if (nodeIndex < 0 || nodeIndex >= static_cast<int>(model.nodes.size()) || visited[nodeIndex])
                    continue;
                visited[nodeIndex]          = true;
                const tinygltf::Node& node  = model.nodes[nodeIndex];
                const glm::mat4       world = parentWorld * NodeLocalMatrix(node);
                if (node.mesh >= 0)
                    // Per the glTF specification, a skinned mesh ignores its node transform (the
                    // joints define its placement). Skinning is not implemented, so the bind pose
                    // is baked at identity instead of applying the node transform.
                    processMesh(node.mesh, node.skin >= 0 ? glm::mat4(1.0f) : world);
                for (int child : node.children)
                    stack.emplace_back(child, world);
            }
        }

        out.ComputeBounds();
        return {};
    }

    Expected<void> LoadGltf(std::string_view path, Mesh& out, const GltfImportOptions& options)
    {
        return LoadGltfImpl(path, out, options, nullptr);
    }

    Expected<void> detail::LoadGltfCachedTextures(std::string_view         path,
                                                  Mesh&                    out,
                                                  const GltfImportOptions& options,
                                                  DerivedCache&            cache)
    {
        return LoadGltfImpl(path, out, options, &cache);
    }

    Expected<Mesh> LoadGltf(std::string_view path, const GltfImportOptions& options)
    {
        Mesh mesh;
        auto result = LoadGltf(path, mesh, options);
        if (!result)
            return std::unexpected(result.error());
        return mesh;
    }
} // namespace vrf
