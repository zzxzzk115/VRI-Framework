/*
 * download.hpp - blocking HTTP(S) download with retry and resume, and zip extraction.
 *
 * Meant for fetching large assets (scenes, datasets) that are not shipped with a program. Both
 * calls block, so they belong on a worker thread; TransferProgress carries their state to the
 * thread that draws the user interface and lets that thread cancel them.
 *
 * Available when the framework is built with vrf_with_download (VRF_WITH_DOWNLOAD), which adds
 * libcurl and miniz.
 */
#pragma once

#if defined(VRF_WITH_DOWNLOAD)

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>

#include "vrf/core/result.hpp"

namespace vrf::net
{
    // Written by the worker, read by any thread.
    struct TransferProgress
    {
        std::atomic<uint64_t> bytesDone {0};
        std::atomic<uint64_t> bytesTotal {0}; // 0 while unknown
        std::atomic<uint32_t> attempt {0};    // 1-based download attempt
        // Set by the owner to stop the operation, which then returns an error.
        std::atomic<bool> cancel {false};
    };

    struct DownloadOptions
    {
        // Expected SHA-256 digest in lower-case hexadecimal. Empty skips the verification; a
        // partial file is then not continued, because the result could not be checked.
        std::string sha256;
        // Size in bytes, if known in advance. Used for the progress display until the server
        // reports it, and to recognize a partial file that is already complete.
        uint64_t expectedSize {0};
        // Attempts before the download fails. The delay between attempts grows from one to
        // eight seconds.
        uint32_t    attempts {5};
        std::string userAgent {"vrf"};
    };

    // Downloads `url` to `target`. The data is written to `target` + ".part" and renamed once the
    // transfer is complete and its digest matches, so `target` never holds a partial file. A
    // failed attempt keeps the bytes it received and the next attempt, also in a later run of the
    // program, requests only the rest. A server without support for range requests and a digest
    // mismatch restart the file from the beginning.
    [[nodiscard]] Expected<void> DownloadFile(const std::string&           url,
                                              const std::filesystem::path& target,
                                              const DownloadOptions&       options  = {},
                                              TransferProgress*            progress = nullptr);

    // Extracts a zip archive into `directory`, creating it if necessary. Existing files are
    // overwritten. An entry whose name would place it outside `directory`, or whose path passes
    // through an existing symbolic link, is an error. The
    // progress counts uncompressed bytes.
    [[nodiscard]] Expected<void> ExtractZip(const std::filesystem::path& archive,
                                            const std::filesystem::path& directory,
                                            TransferProgress*            progress = nullptr);
} // namespace vrf::net

#endif // VRF_WITH_DOWNLOAD
