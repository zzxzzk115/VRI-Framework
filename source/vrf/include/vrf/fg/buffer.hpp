/*
 * buffer.hpp - the buffer object flowing through the frame graph.
 *
 * Mirrors fg::Texture: carries the buffer's last-known access/stage state for
 * VRI's explicit barriers plus a cached view descriptor per view type. Host-visible
 * buffers are written through Write(), which maps the range for the duration of the copy.
 */
#pragma once

#include <cstdint>
#include <unordered_map>

#include <vri/vri.h>

#include "vrf/core/result.hpp"

namespace vrf
{
    class RenderDevice;
}

namespace vrf::fg
{
    enum class BufferType : uint32_t
    {
        UniformBuffer,
        StorageBuffer,
        VertexBuffer,
        IndexBuffer,
        // Storage buffer that may also supply the arguments of CmdDispatchIndirect /
        // CmdDrawIndirect. Kept separate from StorageBuffer because indirect usage has a cost on
        // some backends that a plain compute buffer should not carry. Intended for GPU-driven
        // passes in which a compute pass writes the launch size of its successor and the CPU
        // never reads the count.
        IndirectBuffer,
    };

    class Buffer
    {
    public:
        struct Desc
        {
            BufferType type {BufferType::UniformBuffer};
            uint32_t   stride {1};
            uint64_t   capacity {0};
            // ORed into the usage the type maps to, e.g. VriBufferUsage_ConcurrentQueues for a
            // buffer accessed by both the graphics and compute queues.
            VriBufferUsageFlags extraUsage {0};

            [[nodiscard]] constexpr uint64_t dataSize() const { return stride * capacity; }
            [[nodiscard]] bool               operator==(const Desc&) const = default;
        };

        Buffer() = default;
        ~Buffer();

        Buffer(const Buffer&)            = delete;
        Buffer& operator=(const Buffer&) = delete;
        Buffer(Buffer&& other) noexcept;
        Buffer& operator=(Buffer&& other) noexcept;

        [[nodiscard]] static Expected<Buffer> Create(RenderDevice&, const Desc&);

        [[nodiscard]] VriBuffer*  Handle() const noexcept { return m_buffer; }
        [[nodiscard]] const Desc& GetDesc() const noexcept { return m_desc; }
        [[nodiscard]] uint64_t    GetSize() const noexcept { return m_desc.dataSize(); }
        [[nodiscard]] explicit    operator bool() const noexcept { return m_buffer != nullptr; }

        // View descriptor for shader binding (ConstantBuffer / StorageBuffer).
        [[nodiscard]] VriDescriptor* View(VriDescriptorType);

        // Host-visible write (uniform/storage transient uploads): maps, copies, unmaps.
        // Valid only for buffers created with HostUpload memory, which uniform buffers are.
        void Write(uint64_t offset, uint64_t size, const void* data);

        // Last-known whole-resource state, updated by the barrier helpers.
        VriAccessStage state {VriAccess_None, VriPipelineStage_AllCommands};

    private:
        Buffer(RenderDevice& device, VriBuffer* buffer, const Desc& desc) noexcept;

        void Reset() noexcept;

        RenderDevice* m_device = nullptr;
        VriBuffer*    m_buffer = nullptr;
        Desc          m_desc {};

        std::unordered_map<uint32_t, VriDescriptor*> m_views;
    };
} // namespace vrf::fg
