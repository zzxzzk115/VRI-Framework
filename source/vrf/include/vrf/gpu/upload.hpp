/*
 * upload.hpp - upload of CPU assets to GPU resources.
 *
 * UploadMesh interleaves a Mesh's SoA attributes into a single vertex buffer plus
 * an index buffer; UploadTexture stages an uncompressed CPU Texture into a sampled
 * GPU texture. Both stage through a host-visible buffer and a one-shot submit.
 */
#pragma once

#include <cstdint>
#include <functional>

#include <vri/vri.h>

#include "vrf/asset/mesh.hpp"
#include "vrf/asset/texture.hpp"
#include "vrf/core/result.hpp"
#include "vrf/gpu/handle.hpp"
#include "vrf/gpu/vertex_layout.hpp"

namespace vrf
{
    class RenderDevice;

    // A mesh uploaded into a single interleaved vertex buffer and an index buffer. `layout`
    // describes the vertex buffer: the attributes it carries, in canonical order, with their
    // formats, offsets and stride. UploadMesh writes only the attributes the source mesh has,
    // generating tangents when normals and UVs are present but tangents are not. The layout, and
    // with it the pipeline vertex attributes and the shader variant (VTX_HAS_*), is therefore
    // determined by the mesh rather than by a fixed vertex struct.
    struct GpuMesh
    {
        UniqueBuffer    vertexBuffer;
        UniqueBuffer    indexBuffer;
        uint32_t        vertexCount = 0;
        uint32_t        indexCount  = 0;
        VriIndexType    indexType   = VriIndexType_UInt32;
        GpuVertexLayout layout;
    };

    struct GpuTexture
    {
        UniqueTexture    texture;
        UniqueDescriptor view;
    };

    // rtAccelInput adds VriBufferUsage_AccelerationBuildInput to the vertex and index buffers so
    // that the mesh can back a ray-tracing BLAS (Blas::Create). Requires a device with ray query or
    // ray tracing.
    [[nodiscard]] Expected<GpuMesh> UploadMesh(RenderDevice& device, const Mesh& mesh, bool rtAccelInput = false);
    // extraUsage is ORed into the usage of the created texture, for example
    // VriTextureUsage_ConcurrentQueues for sampled assets that a compute-queue pass also reads.
    [[nodiscard]] Expected<GpuTexture>
    UploadTexture(RenderDevice& device, const Texture& texture, VriTextureUsageFlags extraUsage = 0);

    // Record one-shot GPU work into a transient command buffer, submit and wait. This is the
    // staging submit used by UploadMesh and UploadTexture; it also serves for building acceleration
    // structures and other one-time device work outside a frame loop.
    void ImmediateSubmit(RenderDevice& device, const std::function<void(VriCommandBuffer*)>& record);
} // namespace vrf
