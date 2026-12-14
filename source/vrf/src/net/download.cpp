#if defined(VRF_WITH_DOWNLOAD)

#include "vrf/net/download.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <format>
#include <fstream>
#include <mutex>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include <curl/curl.h>
#include <miniz/miniz.h>

#include "vrf/core/log.hpp"
#include "vrf/core/sha256.hpp"

namespace vrf::net
{
    namespace
    {
        namespace fs = std::filesystem;

        // State of one request, shared by the libcurl callbacks.
        struct Transfer
        {
            std::ofstream     file;
            Sha256            hash;
            TransferProgress* progress {nullptr};
            uint64_t          resumeFrom {0}; // bytes already in the file when the request was sent
        };

        size_t onData(char* data, size_t size, size_t count, void* user)
        {
            auto&        transfer = *static_cast<Transfer*>(user);
            const size_t bytes    = size * count;
            transfer.file.write(data, static_cast<std::streamsize>(bytes));
            if (!transfer.file)
                return 0; // reported by libcurl as a write error
            transfer.hash.Update(data, bytes);
            return bytes;
        }

        int onProgress(void* user, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t)
        {
            auto&             transfer = *static_cast<Transfer*>(user);
            TransferProgress& progress = *transfer.progress;
            progress.bytesDone.store(transfer.resumeFrom + static_cast<uint64_t>(now), std::memory_order_relaxed);
            if (total > 0)
                progress.bytesTotal.store(transfer.resumeFrom + static_cast<uint64_t>(total),
                                          std::memory_order_relaxed);
            // A non-zero return value aborts the transfer.
            return progress.cancel.load(std::memory_order_relaxed) ? 1 : 0;
        }

        enum class Attempt
        {
            Done,
            Retry, // the transfer failed; the bytes received so far are kept
            Fatal
        };

        // One request. The bytes are written to `partial`; if that file exists, the request
        // continues after its last byte.
        Attempt downloadOnce(const std::string&     url,
                             const fs::path&        partial,
                             const DownloadOptions& options,
                             TransferProgress&      progress,
                             std::string&           message)
        {
            static std::once_flag initialized;
            std::call_once(initialized, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });

            std::error_code ignored;
            Transfer        transfer;
            transfer.progress = &progress;

            // Hash the bytes of an earlier attempt, so the digest covers the whole file. Without a
            // digest nothing would show that the partial file belongs to another version of the
            // resource, so it is continued only when the result can be verified.
            if (const auto size = fs::exists(partial, ignored) ? fs::file_size(partial, ignored) : 0;
                !options.sha256.empty() && size > 0 && (options.expectedSize == 0 || size < options.expectedSize))
            {
                std::ifstream     existing {partial, std::ios::binary};
                std::vector<char> buffer(1 << 20);
                while (existing.read(buffer.data(), static_cast<std::streamsize>(buffer.size())) ||
                       existing.gcount() > 0)
                    transfer.hash.Update(buffer.data(), static_cast<size_t>(existing.gcount()));
                // Bytes that cannot be read back cannot be continued either.
                if (existing.bad())
                {
                    transfer.hash = Sha256 {};
                    fs::remove(partial, ignored);
                }
                else
                {
                    transfer.resumeFrom = size;
                }
            }
            transfer.file.open(partial,
                               std::ios::binary | (transfer.resumeFrom != 0 ? std::ios::app : std::ios::trunc));
            if (!transfer.file)
            {
                message = "cannot write " + partial.string();
                return Attempt::Fatal;
            }
            progress.bytesDone.store(transfer.resumeFrom, std::memory_order_relaxed);
            progress.bytesTotal.store(options.expectedSize, std::memory_order_relaxed);

            CURL* curl = curl_easy_init();
            if (curl == nullptr)
            {
                message = "libcurl could not be initialized";
                return Attempt::Fatal;
            }
            char error[CURL_ERROR_SIZE] = "";
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
            curl_easy_setopt(curl, CURLOPT_USERAGENT, options.userAgent.c_str());
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
            // Give up when fewer than 1 KiB/s arrive for half a minute.
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
            curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &onData);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &transfer);
            curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
            curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, &onProgress);
            curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &transfer);
            if (transfer.resumeFrom != 0)
                curl_easy_setopt(curl, CURLOPT_RESUME_FROM_LARGE, static_cast<curl_off_t>(transfer.resumeFrom));
#if defined(__linux__)
            // A statically linked OpenSSL looks for certificates below its own build prefix. Point
            // it at the certificate bundle of the distribution unless the environment names one.
            if (std::getenv("SSL_CERT_FILE") == nullptr && std::getenv("CURL_CA_BUNDLE") == nullptr)
            {
                for (const char* bundle : {"/etc/ssl/certs/ca-certificates.crt",
                                           "/etc/pki/tls/certs/ca-bundle.crt",
                                           "/etc/ssl/ca-bundle.pem",
                                           "/etc/ssl/cert.pem"})
                {
                    if (fs::exists(bundle, ignored))
                    {
                        curl_easy_setopt(curl, CURLOPT_CAINFO, bundle);
                        break;
                    }
                }
            }
#endif
            const CURLcode code   = curl_easy_perform(curl);
            long           status = 0;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
            curl_easy_cleanup(curl);
            // A write that failed only when the buffer was flushed (a full disk, for example)
            // shows here, not in the callback.
            transfer.file.close();
            const bool written = !transfer.file.fail();

            if (progress.cancel.load(std::memory_order_relaxed))
            {
                message = "download cancelled";
                return Attempt::Fatal;
            }
            if (code != CURLE_OK)
            {
                message = std::format("{}: {}", url, error[0] != '\0' ? error : curl_easy_strerror(code));
                // A server that does not accept the range (no support for range requests, or the
                // partial file is not a prefix of what it serves) would refuse it again. Any other
                // failure, such as a lost connection, keeps the partial file for the next attempt.
                if (transfer.resumeFrom != 0 && (code == CURLE_RANGE_ERROR || status == 416))
                    fs::remove(partial, ignored);
                return Attempt::Retry;
            }
            if (!written)
            {
                message = "cannot write " + partial.string();
                return Attempt::Fatal;
            }
            if (!options.sha256.empty() && transfer.hash.Finish() != options.sha256)
            {
                fs::remove(partial, ignored);
                message = std::format("{}: the file does not match its SHA-256 digest", url);
                return Attempt::Retry;
            }
            return Attempt::Done;
        }

        // Waits before the next attempt; false if the operation was cancelled meanwhile.
        bool backOff(uint32_t seconds, const TransferProgress& progress)
        {
            for (uint32_t i = 0; i < seconds * 10; ++i)
            {
                if (progress.cancel.load(std::memory_order_relaxed))
                    return false;
                std::this_thread::sleep_for(std::chrono::milliseconds {100});
            }
            return true;
        }

        // True if an entry name stays inside the extraction directory.
        bool isSafeEntry(const std::string_view name)
        {
            if (name.empty() || name.front() == '/' || name.front() == '\\' || name.find(':') != std::string_view::npos)
                return false;
            for (const auto& part : fs::path {name})
                if (part == "..")
                    return false;
            return true;
        }

        // Output of one archive entry, written in the blocks miniz hands over.
        struct EntryOutput
        {
            std::ofstream     file;
            TransferProgress* progress {nullptr};
            uint64_t          before {0}; // uncompressed bytes of the entries already extracted
        };

        size_t onEntryData(void* user, mz_uint64 offset, const void* data, size_t size)
        {
            auto& output = *static_cast<EntryOutput*>(user);
            // Returning fewer bytes than were offered makes miniz stop the extraction.
            if (output.progress->cancel.load(std::memory_order_relaxed))
                return 0;
            output.file.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
            if (!output.file)
                return 0;
            output.progress->bytesDone.store(output.before + offset + size, std::memory_order_relaxed);
            return size;
        }

        // True if a component of `relative` below `directory` exists as a symbolic link. Writing
        // through such a link would leave the directory although the entry name is safe.
        bool crossesSymlink(const fs::path& directory, const fs::path& relative)
        {
            fs::path current = directory;
            for (const auto& part : relative)
            {
                current /= part;
                std::error_code ignored;
                if (fs::is_symlink(fs::symlink_status(current, ignored)))
                    return true;
            }
            return false;
        }
    } // namespace

    Expected<void> DownloadFile(const std::string&     url,
                                const fs::path&        target,
                                const DownloadOptions& options,
                                TransferProgress*      progress)
    {
        TransferProgress  local;
        TransferProgress& state = progress != nullptr ? *progress : local;

        std::error_code created;
        if (target.has_parent_path())
            fs::create_directories(target.parent_path(), created);

        const uint32_t attempts = (std::max)(options.attempts, 1u);
        const fs::path partial  = fs::path {target}.concat(".part");
        std::string    message;
        for (uint32_t attempt = 0; attempt < attempts; ++attempt)
        {
            state.attempt.store(attempt + 1, std::memory_order_relaxed);
            switch (downloadOnce(url, partial, options, state, message))
            {
                case Attempt::Done: {
                    std::error_code renamed;
                    fs::rename(partial, target, renamed);
                    // Not every standard library replaces an existing file on rename.
                    if (renamed && fs::exists(target, created))
                    {
                        fs::remove(target, created);
                        fs::rename(partial, target, renamed);
                    }
                    if (renamed)
                        return MakeError("DownloadFile: cannot rename " + partial.string() + ": " + renamed.message());
                    return {};
                }
                case Attempt::Fatal:
                    return MakeError("DownloadFile: " + message);
                case Attempt::Retry:
                    LogWarning("vrf: download attempt {} of {} failed: {}", attempt + 1, attempts, message);
                    if (attempt + 1 < attempts && !backOff((std::min)(1u << (std::min)(attempt, 3u), 8u), state))
                        return MakeError("DownloadFile: download cancelled");
                    break;
            }
        }
        return MakeError(
            std::format("DownloadFile: failed after {} attempts; the last error was: {}", attempts, message));
    }

    Expected<void> ExtractZip(const fs::path& archive, const fs::path& directory, TransferProgress* progress)
    {
        TransferProgress  local;
        TransferProgress& state = progress != nullptr ? *progress : local;

        mz_zip_archive zip {};
        if (!mz_zip_reader_init_file(&zip, archive.string().c_str(), 0))
            return MakeError("ExtractZip: cannot open " + archive.string() + ": " +
                             mz_zip_get_error_string(mz_zip_get_last_error(&zip)));

        const auto fail = [&](const std::string& message) -> Expected<void> {
            mz_zip_reader_end(&zip);
            return MakeError("ExtractZip: " + archive.filename().string() + ": " + message);
        };

        const mz_uint count = mz_zip_reader_get_num_files(&zip);
        uint64_t      total = 0;
        for (mz_uint i = 0; i < count; ++i)
        {
            mz_zip_archive_file_stat stat;
            if (!mz_zip_reader_file_stat(&zip, i, &stat))
                return fail("unreadable directory entry");
            total += stat.m_uncomp_size;
        }
        state.bytesDone.store(0, std::memory_order_relaxed);
        state.bytesTotal.store(total, std::memory_order_relaxed);

        uint64_t done = 0;
        for (mz_uint i = 0; i < count; ++i)
        {
            if (state.cancel.load(std::memory_order_relaxed))
                return fail("extraction cancelled");
            mz_zip_archive_file_stat stat;
            if (!mz_zip_reader_file_stat(&zip, i, &stat))
                return fail("unreadable directory entry");
            // The name in the file stat is cut off at a fixed length; read it in full.
            std::string name(mz_zip_reader_get_filename(&zip, i, nullptr, 0), '\0');
            if (name.empty() ||
                mz_zip_reader_get_filename(&zip, i, name.data(), static_cast<mz_uint>(name.size())) == 0)
                return fail("unreadable entry name");
            name.pop_back(); // terminating zero written by miniz
            if (!isSafeEntry(name))
                return fail("entry outside the target directory: " + name);
            if (crossesSymlink(directory, fs::path {name}))
                return fail("entry passes through a symbolic link: " + name);

            const fs::path  target = directory / fs::path {name};
            std::error_code created;
            if (mz_zip_reader_is_file_a_directory(&zip, i))
            {
                fs::create_directories(target, created);
                if (created)
                    return fail("cannot create " + target.string() + ": " + created.message());
                continue;
            }
            fs::create_directories(target.parent_path(), created);
            if (created)
                return fail("cannot create " + target.parent_path().string() + ": " + created.message());
            EntryOutput output;
            output.progress = &state;
            output.before   = done;
            output.file.open(target, std::ios::binary | std::ios::trunc);
            if (!output.file)
                return fail("cannot write " + target.string());
            const bool extracted = mz_zip_reader_extract_to_callback(&zip, i, &onEntryData, &output, 0);
            output.file.close();
            if (!extracted || output.file.fail())
            {
                // Do not leave a truncated file that looks like the entry.
                fs::remove(target, created);
                if (state.cancel.load(std::memory_order_relaxed))
                    return fail("extraction cancelled");
                return fail("cannot extract " + name + ": " +
                            (extracted ? "write error" : mz_zip_get_error_string(mz_zip_get_last_error(&zip))));
            }
            done += stat.m_uncomp_size;
            state.bytesDone.store(done, std::memory_order_relaxed);
        }
        mz_zip_reader_end(&zip);
        return {};
    }
} // namespace vrf::net

#endif // VRF_WITH_DOWNLOAD
