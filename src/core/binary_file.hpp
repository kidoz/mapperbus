#pragma once

#include <filesystem>
#include <functional>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/types.hpp"

namespace mapperbus::core {

enum class SymlinkPolicy { Follow, Reject };

/// Inspect a persistence path without following its last component. A missing
/// path is allowed. Other inspection errors and links fail closed.
[[nodiscard]] Result<void> reject_link(const std::filesystem::path& path, std::string_view label);

/// Checks type and size on the opened file before allocating the buffer.
[[nodiscard]] Result<std::vector<Byte>> read_binary_file_capped(
    const std::string& path,
    std::size_t max_bytes,
    std::string_view label,
    SymlinkPolicy links = SymlinkPolicy::Follow);

/// Publishes the completed stream through an exclusively created sibling file.
[[nodiscard]] Result<void> write_file_atomic(const std::filesystem::path& path,
                                             std::string_view label,
                                             const std::function<void(std::ostream&)>& write);

[[nodiscard]] Result<void> write_binary_file_atomic(const std::filesystem::path& path,
                                                    std::span<const Byte> data,
                                                    std::string_view label);

} // namespace mapperbus::core
