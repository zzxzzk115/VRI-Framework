/*
 * rhi.hpp - vrf::rhi handle aliases: the one adaptation point for VRI's C-ABI handle types.
 *
 * VRI returns ownership as raw pointers to opaque handle types (VriBuffer, VriTexture, ...). These
 * names appear directly in the framework's public headers, so a rename or a change of namespace on
 * the VRI side would affect all of them. This header re-exports the handle set under vrf::rhi::
 * aliases, so that code can name vrf::rhi::Buffer and only this file tracks VRI's spelling.
 *
 * The aliases are plain `using` declarations: vrf::rhi::Buffer is ::VriBuffer, and the two names
 * are interchangeable. A raw VriBuffer* binds to a vrf::rhi::Buffer* parameter and vice versa, so
 * existing headers can keep their direct Vri* references while new code uses the aliases.
 *
 * Only the opaque handles are aliased. Enums, the descriptor and pipeline *Desc structs and
 * VriResult keep their VRI spelling: they are used through their enumerators or by value, and vrf
 * mirrors several of them one to one (see core/result.hpp).
 */
#pragma once

#include <vri/vri.h>

namespace vrf::rhi
{
    using Device           = ::VriDevice;
    using Queue            = ::VriQueue;
    using CommandAllocator = ::VriCommandAllocator;
    using CommandBuffer    = ::VriCommandBuffer;
    using Buffer           = ::VriBuffer;
    using Texture          = ::VriTexture;
    using Descriptor       = ::VriDescriptor; // a single resource view or sampler
    using DescriptorSet    = ::VriDescriptorSet;
    using DescriptorPool   = ::VriDescriptorPool;
    using PipelineLayout   = ::VriPipelineLayout;
    using Pipeline         = ::VriPipeline;
    using PipelineCache    = ::VriPipelineCache;
    using Memory           = ::VriMemory;
    using Fence            = ::VriFence;
    using SwapChain        = ::VriSwapChain;
} // namespace vrf::rhi
