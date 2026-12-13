/*
 * frame.hpp - per-frame command machinery: a command allocator, a command buffer and a timeline
 * fence with its monotonically increasing value.
 *
 * Begin() resets the allocator and opens the command buffer, which is then available through Cmd().
 * Submit() closes it, submits with a timeline signal and waits for completion. The loop is
 * synchronous with one frame in flight, which suits the framework's default present path.
 */
#pragma once

#include <cstdint>

#include <vri/vri.h>

#include "vrf/core/result.hpp"

namespace vrf
{
    class RenderDevice;

    class Frame
    {
    public:
        Frame() = default;
        ~Frame();

        Frame(const Frame&)            = delete;
        Frame& operator=(const Frame&) = delete;
        Frame(Frame&& other) noexcept;
        Frame& operator=(Frame&& other) noexcept;

        [[nodiscard]] static Expected<Frame> Create(RenderDevice& device);

        // Reset the allocator and begin recording; returns the command buffer.
        [[nodiscard]] VriCommandBuffer* Begin();

        // End recording, submit (signalling the timeline fence) and wait for the GPU.
        void Submit();

        [[nodiscard]] VriCommandBuffer* Cmd() const noexcept { return m_cmd; }
        [[nodiscard]] VriFence*         Fence() const noexcept { return m_fence; }
        [[nodiscard]] uint64_t          Value() const noexcept { return m_value; }

    private:
        void Reset() noexcept;

        RenderDevice*        m_device = nullptr;
        VriCommandAllocator* m_alloc  = nullptr;
        VriCommandBuffer*    m_cmd    = nullptr;
        VriFence*            m_fence  = nullptr;
        uint64_t             m_value  = 0;
    };
} // namespace vrf
