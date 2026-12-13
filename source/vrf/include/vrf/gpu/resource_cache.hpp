/*
 * resource_cache.hpp - a generic desc-keyed cache of RAII GPU resources.
 *
 * The general form behind SamplerCache: immutable GPU objects that are requested repeatedly with
 * identical state are created once and shared. The cache is keyed by the key itself, with a hash
 * and an equality predicate, rather than by a precomputed hash value, since a hash collision would
 * then return the wrong resource. Handles are owned as vrf::Unique<T>, so Clear() and destruction
 * free them.
 *
 *   ResourceCache<SamplerKey, VriDescriptor> cache {device};
 *   VriDescriptor* s = cache.GetOrCreate(key, [&]() -> Expected<VriDescriptor*> { ...create... });
 */
#pragma once

#include <cstddef>
#include <unordered_map>

#include "vrf/core/log.hpp"
#include "vrf/core/result.hpp"
#include "vrf/gpu/handle.hpp"

namespace vrf
{
    class RenderDevice;

    // FNV-1a over the bytes of a trivially copyable type, for building key hashers. Equality must
    // still compare the bytes; the hash only selects the bucket.
    template<class T>
    [[nodiscard]] inline size_t HashPodBytes(const T& value) noexcept
    {
        const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
        size_t      hash  = 14695981039346656037ull;
        for (size_t i = 0; i < sizeof(T); ++i)
        {
            hash ^= bytes[i];
            hash *= 1099511628211ull;
        }
        return hash;
    }

    template<class Key, class Handle, class Hash = std::hash<Key>, class Eq = std::equal_to<Key>>
    class ResourceCache
    {
    public:
        ResourceCache() = default;
        explicit ResourceCache(RenderDevice& device) : m_device {&device} {}

        ResourceCache(const ResourceCache&)                = delete;
        ResourceCache& operator=(const ResourceCache&)     = delete;
        ResourceCache(ResourceCache&&) noexcept            = default;
        ResourceCache& operator=(ResourceCache&&) noexcept = default;

        // Return the cached handle for `key`, or create it via `factory` (which returns
        // Expected<Handle*>) and cache it as a Unique<Handle>. Null on creation failure.
        template<class Factory>
        [[nodiscard]] Handle* GetOrCreate(const Key& key, Factory&& factory)
        {
            if (const auto it = m_map.find(key); it != m_map.end())
            {
                return it->second.get();
            }
            auto created = factory();
            if (!created)
            {
                LogError("ResourceCache: create failed ({})", created.error().message);
                return nullptr;
            }
            auto [it, _] = m_map.emplace(key, Unique<Handle> {*m_device, *created});
            return it->second.get();
        }

        void                      Clear() noexcept { m_map.clear(); } // Unique frees each entry
        [[nodiscard]] std::size_t Size() const noexcept { return m_map.size(); }

    private:
        RenderDevice*                                     m_device {nullptr};
        std::unordered_map<Key, Unique<Handle>, Hash, Eq> m_map;
    };
} // namespace vrf
