#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "vrf/core/sha256.hpp"

namespace
{
    namespace fs = std::filesystem;

    std::string digest(const std::string& text)
    {
        vrf::Sha256 hash;
        hash.Update(text.data(), text.size());
        return hash.Finish();
    }
} // namespace

TEST_CASE("Sha256 matches the FIPS 180-4 test vectors")
{
    CHECK(digest("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(digest("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(digest("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(digest(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("Sha256 is independent of how the input is split")
{
    const std::string text(1000, 'x');
    vrf::Sha256       hash;
    for (size_t offset = 0; offset < text.size(); offset += 7)
        hash.Update(text.data() + offset, (std::min<size_t>)(7, text.size() - offset));
    CHECK(hash.Finish() == digest(text));
}

#if defined(VRF_TEST_DOWNLOAD)

#include <miniz/miniz.h>

#include "vrf/net/download.hpp"

namespace
{
    struct Scratch
    {
        fs::path root =
            fs::temp_directory_path() /
            ("vrf-download-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        Scratch() { fs::create_directories(root); }
        ~Scratch()
        {
            std::error_code ignored;
            fs::remove_all(root, ignored);
        }
    };

    std::string payload()
    {
        std::string data(300000, '\0');
        for (size_t i = 0; i < data.size(); ++i)
            data[i] = static_cast<char>((i * 31 + i / 251) & 0xFF);
        return data;
    }

    void write(const fs::path& path, const std::string& data)
    {
        std::ofstream {path, std::ios::binary}.write(data.data(), static_cast<std::streamsize>(data.size()));
    }

    std::string read(const fs::path& path)
    {
        std::ifstream file {path, std::ios::binary};
        return {std::istreambuf_iterator<char> {file}, std::istreambuf_iterator<char> {}};
    }

    // file:// URL of a local path; libcurl serves it with the same resume logic as HTTP.
    std::string fileUrl(const fs::path& path)
    {
        const std::string generic = path.generic_string();
        return (generic.front() == '/' ? "file://" : "file:///") + generic;
    }
} // namespace

TEST_CASE("DownloadFile writes the file and verifies its digest")
{
    Scratch           scratch;
    const std::string data = payload();
    write(scratch.root / "source.bin", data);
    const fs::path target = scratch.root / "out" / "copy.bin";

    vrf::net::TransferProgress progress;
    const auto                 done = vrf::net::DownloadFile(
        fileUrl(scratch.root / "source.bin"), target, {.sha256 = digest(data), .expectedSize = data.size()}, &progress);
    REQUIRE_MESSAGE(done.has_value(), done.error().message);
    CHECK(read(target) == data);
    CHECK(progress.bytesDone.load() == data.size());
    CHECK_FALSE(fs::exists(fs::path {target}.concat(".part")));
}

TEST_CASE("DownloadFile replaces an existing target")
{
    Scratch           scratch;
    const std::string data = payload();
    write(scratch.root / "source.bin", data);
    const fs::path target = scratch.root / "copy.bin";
    write(target, "old contents");

    const auto done = vrf::net::DownloadFile(fileUrl(scratch.root / "source.bin"), target, {.sha256 = digest(data)});
    REQUIRE_MESSAGE(done.has_value(), done.error().message);
    CHECK(read(target) == data);
}

TEST_CASE("DownloadFile keeps a partial file when the source cannot be reached")
{
    Scratch        scratch;
    const fs::path target  = scratch.root / "copy.bin";
    const fs::path partial = fs::path {target}.concat(".part");
    write(partial, std::string(1000, 'p'));

    // Nothing listens on the discard port of the local host, so the connection is refused.
    const auto done =
        vrf::net::DownloadFile("http://127.0.0.1:9/file.bin", target, {.sha256 = digest("x"), .attempts = 1});
    CHECK_FALSE(done.has_value());
    CHECK(fs::file_size(partial) == 1000);
}

TEST_CASE("DownloadFile does not continue a partial file without a digest")
{
    Scratch           scratch;
    const std::string data = payload();
    write(scratch.root / "source.bin", data);
    const fs::path target = scratch.root / "copy.bin";
    write(fs::path {target}.concat(".part"), std::string(100000, 'z'));

    const auto done = vrf::net::DownloadFile(fileUrl(scratch.root / "source.bin"), target);
    REQUIRE_MESSAGE(done.has_value(), done.error().message);
    CHECK(read(target) == data);
}

TEST_CASE("ExtractZip reports a directory that cannot be created")
{
    Scratch scratch;
    fs::create_directories(scratch.root / "out");
    write(scratch.root / "out" / "a", "a file where the archive has a directory");

    const fs::path archive = scratch.root / "dir.zip";
    REQUIRE(mz_zip_add_mem_to_archive_file_in_place(
        archive.string().c_str(), "a/", nullptr, 0, nullptr, 0, MZ_DEFAULT_COMPRESSION));
    CHECK_FALSE(vrf::net::ExtractZip(archive, scratch.root / "out").has_value());

    const fs::path nested = scratch.root / "nested.zip";
    REQUIRE(mz_zip_add_mem_to_archive_file_in_place(
        nested.string().c_str(), "a/file.txt", "x", 1, nullptr, 0, MZ_DEFAULT_COMPRESSION));
    CHECK_FALSE(vrf::net::ExtractZip(nested, scratch.root / "out").has_value());
}

TEST_CASE("DownloadFile continues a partial file")
{
    Scratch           scratch;
    const std::string data = payload();
    write(scratch.root / "source.bin", data);
    const fs::path target = scratch.root / "copy.bin";
    write(fs::path {target}.concat(".part"), data.substr(0, 100000));

    const auto done = vrf::net::DownloadFile(
        fileUrl(scratch.root / "source.bin"), target, {.sha256 = digest(data), .expectedSize = data.size()});
    REQUIRE_MESSAGE(done.has_value(), done.error().message);
    CHECK(read(target) == data);
}

TEST_CASE("DownloadFile discards a partial file that does not belong to the source")
{
    Scratch           scratch;
    const std::string data = payload();
    write(scratch.root / "source.bin", data);
    const fs::path target = scratch.root / "copy.bin";
    write(fs::path {target}.concat(".part"), std::string(100000, 'z'));

    // The first attempt resumes after the foreign bytes and fails the digest; the second starts
    // again from the beginning.
    const auto done = vrf::net::DownloadFile(
        fileUrl(scratch.root / "source.bin"), target, {.sha256 = digest(data), .expectedSize = data.size()});
    REQUIRE_MESSAGE(done.has_value(), done.error().message);
    CHECK(read(target) == data);
}

TEST_CASE("DownloadFile reports a wrong digest and a missing source without leaving the target")
{
    Scratch           scratch;
    const std::string data = payload();
    write(scratch.root / "source.bin", data);
    const fs::path target = scratch.root / "copy.bin";

    const auto mismatch = vrf::net::DownloadFile(
        fileUrl(scratch.root / "source.bin"), target, {.sha256 = digest("other"), .attempts = 1});
    CHECK_FALSE(mismatch.has_value());
    CHECK_FALSE(fs::exists(target));
    CHECK_FALSE(fs::exists(fs::path {target}.concat(".part")));

    const auto missing = vrf::net::DownloadFile(fileUrl(scratch.root / "absent.bin"), target, {.attempts = 1});
    CHECK_FALSE(missing.has_value());
    CHECK_FALSE(fs::exists(target));
}

TEST_CASE("DownloadFile stops when it is cancelled")
{
    Scratch scratch;
    write(scratch.root / "source.bin", payload());
    vrf::net::TransferProgress progress;
    progress.cancel.store(true);
    const auto done =
        vrf::net::DownloadFile(fileUrl(scratch.root / "source.bin"), scratch.root / "copy.bin", {}, &progress);
    CHECK_FALSE(done.has_value());
    CHECK_FALSE(fs::exists(scratch.root / "copy.bin"));
}

TEST_CASE("ExtractZip restores nested files and rejects entries outside the directory")
{
    Scratch           scratch;
    const std::string data = payload();

    const fs::path archive = scratch.root / "good.zip";
    REQUIRE(mz_zip_add_mem_to_archive_file_in_place(
        archive.string().c_str(), "a/b/data.bin", data.data(), data.size(), nullptr, 0, MZ_DEFAULT_COMPRESSION));
    REQUIRE(mz_zip_add_mem_to_archive_file_in_place(
        archive.string().c_str(), "top.txt", "hello", 5, nullptr, 0, MZ_DEFAULT_COMPRESSION));

    vrf::net::TransferProgress progress;
    const auto                 extracted = vrf::net::ExtractZip(archive, scratch.root / "out", &progress);
    REQUIRE_MESSAGE(extracted.has_value(), extracted.error().message);
    CHECK(read(scratch.root / "out" / "a" / "b" / "data.bin") == data);
    CHECK(read(scratch.root / "out" / "top.txt") == "hello");
    CHECK(progress.bytesDone.load() == data.size() + 5);
    CHECK(progress.bytesTotal.load() == data.size() + 5);

    const fs::path escaping = scratch.root / "bad.zip";
    REQUIRE(mz_zip_add_mem_to_archive_file_in_place(
        escaping.string().c_str(), "../escaped.txt", "x", 1, nullptr, 0, MZ_DEFAULT_COMPRESSION));
    CHECK_FALSE(vrf::net::ExtractZip(escaping, scratch.root / "out2").has_value());
    CHECK_FALSE(fs::exists(scratch.root / "escaped.txt"));

    CHECK_FALSE(vrf::net::ExtractZip(scratch.root / "absent.zip", scratch.root / "out3").has_value());
}

TEST_CASE("ExtractZip removes a truncated entry and Sha256File reports a missing file")
{
    Scratch           scratch;
    const std::string data    = payload();
    const fs::path    archive = scratch.root / "one.zip";
    REQUIRE(mz_zip_add_mem_to_archive_file_in_place(
        archive.string().c_str(), "data.bin", data.data(), data.size(), nullptr, 0, MZ_DEFAULT_COMPRESSION));

    vrf::net::TransferProgress progress;
    progress.cancel.store(true);
    CHECK_FALSE(vrf::net::ExtractZip(archive, scratch.root / "out", &progress).has_value());
    CHECK_FALSE(fs::exists(scratch.root / "out" / "data.bin"));

    CHECK_FALSE(vrf::Sha256File(scratch.root / "absent.bin").has_value());
    const auto hashed = vrf::Sha256File(archive);
    REQUIRE(hashed.has_value());
    CHECK(hashed->size() == 64);
}

TEST_CASE("ExtractZip keeps entry names longer than the fixed-size name of the file stat")
{
    Scratch scratch;
    // Twelve nested directories of 50 characters give a name of more than 511 bytes while the
    // full path stays within the limits of the file system.
    std::string name;
    for (int i = 0; i < 12; ++i)
        name += std::string(50, static_cast<char>('a' + i)) + '/';
    name += "leaf.txt";
    REQUIRE(name.size() > 511);

    const fs::path archive = scratch.root / "long.zip";
    REQUIRE(mz_zip_add_mem_to_archive_file_in_place(
        archive.string().c_str(), name.c_str(), "deep", 4, nullptr, 0, MZ_DEFAULT_COMPRESSION));
    const fs::path out       = scratch.root / "o";
    const auto     extracted = vrf::net::ExtractZip(archive, out);
    // A path this long may exceed the limit of the platform; then the entry must fail and not
    // appear under a shortened name.
    std::error_code ignored;
    if (extracted)
        CHECK(read(out / fs::path {name}) == "deep");
    else
        CHECK_FALSE(fs::exists(out / fs::path {name.substr(0, 511)}, ignored));
}

TEST_CASE("ExtractZip does not write through a symbolic link in the directory")
{
    Scratch scratch;
    fs::create_directories(scratch.root / "elsewhere");
    fs::create_directories(scratch.root / "out");
    std::error_code linked;
    fs::create_directory_symlink(scratch.root / "elsewhere", scratch.root / "out" / "a", linked);
    if (linked)
        return; // the platform or the account does not allow symbolic links

    const fs::path archive = scratch.root / "link.zip";
    REQUIRE(mz_zip_add_mem_to_archive_file_in_place(
        archive.string().c_str(), "a/file.txt", "x", 1, nullptr, 0, MZ_DEFAULT_COMPRESSION));
    CHECK_FALSE(vrf::net::ExtractZip(archive, scratch.root / "out").has_value());
    CHECK_FALSE(fs::exists(scratch.root / "elsewhere" / "file.txt"));
}

#endif // VRF_TEST_DOWNLOAD
