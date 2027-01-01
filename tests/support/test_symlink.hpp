#pragma once

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <system_error>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace mapperbus::tests {
// MinGW can return ENOSYS for std::filesystem::create_symlink even on NTFS.
inline void make_test_symlink(const std::filesystem::path& target,
                              const std::filesystem::path& link,
                              bool directory = false) {
#if defined(_WIN32)
    const DWORD flags = directory ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0;
    if (CreateSymbolicLinkW(link.c_str(), target.c_str(), flags))
        return;
    auto code = GetLastError();
    if (code == ERROR_PRIVILEGE_NOT_HELD) {
        if (CreateSymbolicLinkW(
                link.c_str(), target.c_str(), flags | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE))
            return;
        code = GetLastError();
    }
    if (code == ERROR_PRIVILEGE_NOT_HELD || code == ERROR_NOT_SUPPORTED)
        SKIP("Cannot create symlinks: Windows error " << code);
    FAIL("Cannot create symlink: Windows error " << code);
#else
    std::error_code error;
    if (directory)
        std::filesystem::create_directory_symlink(target, link, error);
    else
        std::filesystem::create_symlink(target, link, error);
    if (error == std::errc::permission_denied || error == std::errc::operation_not_permitted ||
        error == std::errc::operation_not_supported || error == std::errc::function_not_supported)
        SKIP("Cannot create symlinks: " << error.message());
    REQUIRE_FALSE(error);
#endif
}
} // namespace mapperbus::tests
