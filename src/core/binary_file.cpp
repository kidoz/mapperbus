#include "core/binary_file.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <sstream>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace mapperbus::core {
namespace {
#if defined(_WIN32)
using Handle = HANDLE;
const auto kInvalid = INVALID_HANDLE_VALUE;
#else
using Handle = int;
constexpr int kInvalid = -1;
#endif

struct File {
    explicit File(Handle handle = kInvalid) : value(handle) {}
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    ~File() {
        close();
    }
    bool close() {
        if (value == kInvalid)
            return true;
        const auto handle = std::exchange(value, kInvalid);
#if defined(_WIN32)
        return CloseHandle(handle) != 0;
#else
        return ::close(handle) == 0;
#endif
    }
    Handle value;
};

constexpr std::size_t kChunk = 1024 * 1024;

bool write_all(Handle handle, std::span<const Byte> bytes) {
    while (!bytes.empty()) {
        const auto count = std::min(bytes.size(), kChunk);
#if defined(_WIN32)
        DWORD written = 0;
        if (!WriteFile(handle, bytes.data(), static_cast<DWORD>(count), &written, nullptr) ||
            written == 0)
            return false;
#else
        const auto written = ::write(handle, bytes.data(), count);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            return false;
#endif
        bytes = bytes.subspan(static_cast<std::size_t>(written));
    }
#if defined(_WIN32)
    return FlushFileBuffers(handle) != 0;
#else
    return fsync(handle) == 0;
#endif
}
} // namespace

Result<void> reject_link(const std::filesystem::path& path, std::string_view label) {
    if (path.empty())
        return {};
    if (path.native().contains('\0'))
        return std::unexpected("Invalid " + std::string(label) + " path");
    // A trailing separator otherwise makes symlink_status follow directory links.
    auto entry = path;
    while ((!entry.has_filename() || entry.filename() == ".") && entry.has_relative_path())
        entry = entry.parent_path();
    if (entry.empty())
        return {};
#if defined(_WIN32)
    const auto attributes = GetFileAttributesW(entry.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const auto code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND)
            return {};
        return std::unexpected("Cannot check " + std::string(label) + ": " + path.string());
    }
    const bool link = (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    std::error_code error;
    const auto status = std::filesystem::symlink_status(entry, error);
    if (error && error != std::errc::no_such_file_or_directory)
        return std::unexpected("Cannot check " + std::string(label) + ": " + path.string() + ": " +
                               error.message());
    const bool link = std::filesystem::is_symlink(status);
#endif
    if (link)
        return std::unexpected(std::string(label) + " is a symbolic link: " + path.string());
    return {};
}

Result<std::vector<Byte>> read_binary_file_capped(const std::string& path,
                                                  std::size_t max_bytes,
                                                  std::string_view label,
                                                  SymlinkPolicy links) {
    const auto invalid = [&] {
        return std::unexpected("Failed to open " + std::string(label) + ": " + path +
                               " (not an accessible regular file)");
    };
    if (path.contains('\0'))
        return invalid();
#if defined(_WIN32)
    const bool reject = links == SymlinkPolicy::Reject;
    File file(CreateFileW(std::filesystem::path(path).c_str(),
                          GENERIC_READ,
                          FILE_SHARE_READ | FILE_SHARE_DELETE,
                          nullptr,
                          OPEN_EXISTING,
                          reject ? FILE_FLAG_OPEN_REPARSE_POINT : FILE_ATTRIBUTE_NORMAL,
                          nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    if (file.value == kInvalid || GetFileType(file.value) != FILE_TYPE_DISK ||
        !GetFileInformationByHandle(file.value, &info) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (reject && (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)))
        return invalid();
    const auto size = (static_cast<std::uint64_t>(info.nFileSizeHigh) << 32U) | info.nFileSizeLow;
#else
    // O_NONBLOCK prevents waiting on a FIFO before the file-type check.
    const int flags = O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY |
                      (links == SymlinkPolicy::Reject ? O_NOFOLLOW : 0);
    File file(open(path.c_str(), flags));
    struct stat info;
    if (file.value == kInvalid || fstat(file.value, &info) != 0 || !S_ISREG(info.st_mode) ||
        info.st_size < 0)
        return invalid();
    const auto size = static_cast<std::uint64_t>(info.st_size);
#endif
    if (size > max_bytes)
        return std::unexpected(std::string(label) + " exceeds maximum size: " + path);

    std::vector<Byte> data(static_cast<std::size_t>(size));
    auto remaining = std::span(data);
    while (!remaining.empty()) {
        const auto count = std::min(remaining.size(), kChunk);
#if defined(_WIN32)
        DWORD received = 0;
        if (!ReadFile(
                file.value, remaining.data(), static_cast<DWORD>(count), &received, nullptr) ||
            received == 0)
#else
        const auto received = ::read(file.value, remaining.data(), count);
        if (received < 0 && errno == EINTR)
            continue;
        if (received <= 0)
#endif
            return std::unexpected("Failed to read " + std::string(label) + ": " + path);
        remaining = remaining.subspan(static_cast<std::size_t>(received));
    }
    return data;
}

Result<void> write_file_atomic(const std::filesystem::path& path,
                               std::string_view label,
                               const std::function<void(std::ostream&)>& write) {
    std::ostringstream stream;
    write(stream);
    if (!stream.good())
        return std::unexpected("Failed to write " + std::string(label) + ": " + path.string());
    const auto text = stream.view();
    return write_binary_file_atomic(
        path, {reinterpret_cast<const Byte*>(text.data()), text.size()}, label);
}

Result<void> write_binary_file_atomic(const std::filesystem::path& destination,
                                      std::span<const Byte> data,
                                      std::string_view label) {
    const auto fail = [&](std::string_view action) -> Result<void> {
        return std::unexpected("Failed to " + std::string(action) + " " + std::string(label) +
                               ": " + destination.string());
    };
    if (destination.filename().empty() || destination.native().contains('\0'))
        return fail("open");
    if (auto checked = reject_link(destination, label); !checked)
        return checked;
    const auto parent = destination.has_parent_path() ? destination.parent_path() : ".";
#if !defined(_WIN32)
    File directory(open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (directory.value == kInvalid)
        return fail("open");
    const auto target = destination.filename();
#endif
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    for (int attempt = 0; attempt < 8; ++attempt) {
        const auto name =
            ".mapperbus-write-" + std::to_string(nonce) + "-" + std::to_string(attempt) + ".tmp";
#if defined(_WIN32)
        const auto temporary = parent / name;
        File file(CreateFileW(temporary.c_str(),
                              GENERIC_WRITE,
                              0,
                              nullptr,
                              CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL,
                              nullptr));
        if (file.value == kInvalid)
            continue;
        const bool synced = write_all(file.value, data);
        const bool closed = file.close();
        if (synced && closed &&
            MoveFileExW(temporary.c_str(),
                        destination.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return {};
        DeleteFileW(temporary.c_str());
#else
        // Bind creation, cleanup and publication to one directory. The private
        // mode is in effect before the first byte is written.
        File file(openat(directory.value,
                         name.c_str(),
                         O_WRONLY | O_CLOEXEC | O_CREAT | O_EXCL | O_NOFOLLOW,
                         0600));
        if (file.value == kInvalid)
            continue;
        const bool synced = write_all(file.value, data);
        struct stat opened;
        struct stat named;
        if (fstat(file.value, &opened) != 0 ||
            fstatat(directory.value, name.c_str(), &named, AT_SYMLINK_NOFOLLOW) != 0 ||
            opened.st_dev != named.st_dev || opened.st_ino != named.st_ino)
            return fail("verify");
        const bool closed = file.close();
        if (synced && closed &&
            renameat(directory.value, name.c_str(), directory.value, target.c_str()) == 0)
            return {};
        unlinkat(directory.value, name.c_str(), 0);
#endif
        return fail(synced && closed ? "replace" : "write");
    }
    return fail("open");
}
} // namespace mapperbus::core
