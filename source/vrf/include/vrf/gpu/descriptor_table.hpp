/*
 * descriptor_table.hpp - an indexed descriptor table (its own descriptor set).
 *
 * Uses hardware bindless (a runtime-sized, partially bound descriptor array) when the device
 * supports it (VriDeviceDesc::hasBindless) and a fixed-capacity descriptor array otherwise, as
 * non-bindless backends such as Metal require. The API and the shader are the same in both cases:
 * the shader indexes the array by an integer. On the fixed-capacity path every slot must hold a
 * valid descriptor, so Commit() fills unwritten slots with Desc::fallbackDescriptor, typically a
 * 1x1 white texture.
 *
 * Usage: declare a compatible set in the pipeline layout from Range() and RegisterSpace(), populate
 * the table with Write() or Add(), call Commit(), then bind with
 * CmdSetDescriptorSet(RegisterSpace(), DescriptorSet()).
 */
#pragma once

#include <cstdint>
#include <vector>

#include <vri/vri.h>

#include "vrf/core/result.hpp"
#include "vrf/gpu/handle.hpp"

namespace vrf
{
    class RenderDevice;

    class DescriptorTable
    {
    public:
        struct Desc
        {
            VriDescriptorType   type {VriDescriptorType_Texture};
            uint32_t            capacity {1024};
            uint32_t            registerSpace {0}; // set index in the shader
            uint32_t            baseRegister {0};  // binding within the set
            VriShaderStageFlags stages {VriShaderStage_AllGraphics | VriShaderStage_Compute};
            VriTextureViewType  viewType {VriTextureViewType_2D}; // texture ranges only (static on WebGPU)
            VriDescriptor*      fallbackDescriptor {nullptr};     // fills unwritten slots on Commit
        };

        DescriptorTable() = default;

        [[nodiscard]] static Expected<DescriptorTable> Create(RenderDevice&, const Desc&);

        // Write() stages a descriptor at an explicit index and Add() appends one. Staged entries
        // take effect at Commit().
        void                   Write(uint32_t index, VriDescriptor* view);
        [[nodiscard]] uint32_t Add(VriDescriptor* view); // returns index, or Capacity() on overflow
        void                   Clear();                  // reset staged entries (keeps the GPU set)
        void                   Commit();                 // flush staged writes to the GPU set

        [[nodiscard]] VriDescriptorSet* DescriptorSet() const noexcept { return m_set; }
        [[nodiscard]] uint32_t          RegisterSpace() const noexcept { return m_desc.registerSpace; }
        [[nodiscard]] uint32_t          Capacity() const noexcept { return m_desc.capacity; }
        [[nodiscard]] uint32_t          Count() const noexcept { return m_count; }
        [[nodiscard]] bool              IsBindless() const noexcept { return m_bindless; }

        // The set-layout range this table occupies, for building a compatible pipeline layout.
        [[nodiscard]] VriDescriptorRangeDesc Range() const noexcept;

    private:
        RenderDevice*               m_device {nullptr};
        Desc                        m_desc {};
        bool                        m_bindless {false};
        UniquePipelineLayout        m_layout;        // minimal layout to allocate the set from
        UniqueDescriptorPool        m_pool;          // owns m_set
        VriDescriptorSet*           m_set {nullptr}; // non-owning (freed with the pool)
        std::vector<VriDescriptor*> m_entries;       // staged, size == capacity
        uint32_t                    m_count {0};
        bool                        m_dirty {false};
    };
} // namespace vrf
