/*
 * vertex_layout.hpp - compact, attribute-driven GPU vertex layout.
 *
 * A mesh carries only the attributes it has, so the framework does not assume a fixed vertex
 * struct. GpuVertexLayout describes the interleaved GPU vertex for a given VertexAttribute mask:
 * each present attribute, in a fixed canonical order, has a VriFormat and a byte offset, and the
 * vertex has a tight stride.
 *
 * The same mask determines (a) the interleaving in UploadMesh, (b) the pipeline's vertex attributes
 * and (c) the shader variant keywords (VTX_HAS_*), so the three agree. VRI matches vertex
 * attributes to shader input locations by position, in the order they are added, with no explicit
 * location field. The canonical order here must therefore match the compact input locations of the
 * shader variant: position first, then each present attribute in this order.
 */
#pragma once

#include <cstdint>
#include <vector>

#include <vri/vri.h>

#include "vrf/asset/vertex.hpp"

namespace vrf
{
    // One interleaved attribute: which attribute, its GPU format, and byte offset within a vertex.
    struct GpuVertexAttribute
    {
        VertexAttribute attribute;
        VriFormat       format;
        uint32_t        offset;
    };

    // The interleaved vertex layout for a VertexAttribute mask. `attributes` are in canonical
    // order (position, normal, tangent, color, texCoord0, texCoord1), skipping absent ones; the
    // Nth entry therefore corresponds to shader input location N.
    struct GpuVertexLayout
    {
        VertexAttribute                 mask   = VertexAttribute::Position;
        uint32_t                        stride = 0;
        std::vector<GpuVertexAttribute> attributes;

        [[nodiscard]] bool Has(VertexAttribute a) const noexcept { return HasAttribute(mask, a); }
    };

    namespace detail
    {
        // Canonical attribute order with GPU format and element size in bytes. Position is always
        // first.
        struct VertexAttributeInfo
        {
            VertexAttribute attribute;
            VriFormat       format;
            uint32_t        size;
        };

        inline constexpr VertexAttributeInfo kVertexAttributeOrder[] = {
            {VertexAttribute::Position, VriFormat_RGB32_SFLOAT, 12},
            {VertexAttribute::Normal, VriFormat_RGB32_SFLOAT, 12},
            {VertexAttribute::Tangent, VriFormat_RGBA32_SFLOAT, 16}, // xyz and handedness (w)
            {VertexAttribute::Color, VriFormat_RGBA32_SFLOAT, 16},
            {VertexAttribute::TexCoord0, VriFormat_RG32_SFLOAT, 8},
            {VertexAttribute::TexCoord1, VriFormat_RG32_SFLOAT, 8},
        };
    } // namespace detail

    // Build a compact interleaved layout for `mask`. Position is always included, since every mesh
    // has it.
    [[nodiscard]] inline GpuVertexLayout MakeVertexLayout(VertexAttribute mask)
    {
        GpuVertexLayout layout;
        layout.mask     = mask | VertexAttribute::Position;
        uint32_t offset = 0;
        for (const detail::VertexAttributeInfo& info : detail::kVertexAttributeOrder)
        {
            if (!HasAttribute(layout.mask, info.attribute))
                continue;
            layout.attributes.push_back({info.attribute, info.format, offset});
            offset += info.size;
        }
        layout.stride = offset;
        return layout;
    }
} // namespace vrf
