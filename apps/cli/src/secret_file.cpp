// SPDX-License-Identifier: AGPL-3.0-only
#include "euxis/cli/secret_file.hpp"

#include <atomic>
#include <cerrno>
#include <cstdio>  // rename
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace euxis::cli {
namespace {

namespace fs = std::filesystem;

// A name next to `path` that no other writer in this process uses.
auto temp_name(const fs::path& path) -> fs::path {
    static std::atomic<unsigned> counter{0};
    auto name = path;
    name += ".tmp-" + std::to_string(::getpid()) + "-" + std::to_string(counter++);
    return name;
}

auto errno_message(const fs::path& path) -> std::string {
    return path.string() + ": " + std::strerror(errno);
}

// Write all of `content` to `fd` and sync it.
auto write_all(int fd, std::string_view content) -> bool {
    while (!content.empty()) {
        const auto n = ::write(fd, content.data(), content.size());
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        content.remove_prefix(static_cast<std::size_t>(n));
    }
    return ::fsync(fd) == 0;
}

}  // namespace

auto write_secret_file(const fs::path& path, std::string_view content)
    -> std::expected<void, std::string> {
    std::error_code ec;
    if (path.has_parent_path())
        fs::create_directories(path.parent_path(), ec);
    const auto temp = temp_name(path);
    const int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0)
        return std::unexpected(errno_message(temp));
    // 0600 & ~umask can only be narrower; fchmod makes it exactly 0600.
    const bool written = ::fchmod(fd, 0600) == 0 && write_all(fd, content);
    const bool closed = ::close(fd) == 0;
    // rename() replaces a symlink at `path` itself, never its target.
    if (!written || !closed || ::rename(temp.c_str(), path.c_str()) != 0) {
        auto error = errno_message(path);
        ::unlink(temp.c_str());
        return std::unexpected(error);
    }
    return {};
}

}  // namespace euxis::cli
