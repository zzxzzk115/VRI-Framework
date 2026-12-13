/*
 * sampler_cache.hpp - sampler descriptor cache keyed by the sampler desc.
 *
 * Samplers are small immutable objects requested repeatedly with identical state (per pass, per
 * material). The cache returns one VriDescriptor per distinct desc and owns all of them. It is a
 * thin wrapper over the generic ResourceCache, keyed by the full desc with memcmp equality, so a
 * hash collision cannot alias two samplers.
 */
#pragma once

#include <cstring>

#include <vri/vri.h>

#include "vrf/gpu/resource_cache.hpp"

namespace vrf
{
    class RenderDevice;

    namespace detail
    {
        struct SamplerKey
        {
            VriSamplerDesc desc;
            bool           operator==(const SamplerKey& o) const noexcept
            {
                return std::memcmp(&desc, &o.desc, sizeof(desc)) == 0; // byte-exact comparison
            }
        };
        struct SamplerKeyHash
        {
            size_t operator()(const SamplerKey& k) const noexcept { return HashPodBytes(k.desc); }
        };
    } // namespace detail

    class SamplerCache
    {
    public:
        SamplerCache() = default;
        explicit SamplerCache(RenderDevice& device) : m_device {&device}, m_cache {device} {}

        SamplerCache(const SamplerCache&)                = delete;
        SamplerCache& operator=(const SamplerCache&)     = delete;
        SamplerCache(SamplerCache&&) noexcept            = default;
        SamplerCache& operator=(SamplerCache&&) noexcept = default;

        // Return the cached sampler for the desc, creating it on first use; nullptr on creation
        // failure.
        [[nodiscard]] VriDescriptor* Get(const VriSamplerDesc&);

        void Clear() noexcept { m_cache.Clear(); }

    private:
        RenderDevice*                                                            m_device {nullptr};
        ResourceCache<detail::SamplerKey, VriDescriptor, detail::SamplerKeyHash> m_cache;
    };
} // namespace vrf
