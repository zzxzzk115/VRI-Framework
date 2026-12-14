/*
 * sha256.hpp - SHA-256 message digest (FIPS 180-4).
 *
 * Used to verify downloaded files. The digest is computed incrementally, so a file can be
 * hashed while it is written or read in blocks.
 */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

#include "vrf/core/result.hpp"

namespace vrf
{
    class Sha256
    {
    public:
        void Update(const void* data, size_t size);

        // Lower-case hexadecimal digest of everything passed to Update. The object must not be
        // updated afterwards.
        [[nodiscard]] std::string Finish();

    private:
        void compress();

        std::array<uint32_t, 8>
            m_State {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
        std::array<uint8_t, 64> m_Block {};
        size_t                  m_Fill {0};
        uint64_t                m_Length {0};
    };

    // Digest of a file's contents.
    [[nodiscard]] Expected<std::string> Sha256File(const std::filesystem::path& path);
} // namespace vrf
