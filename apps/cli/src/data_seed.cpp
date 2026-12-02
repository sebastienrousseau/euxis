// SPDX-License-Identifier: AGPL-3.0-only
#include "euxis/cli/data_seed.hpp"

#include <array>
#include <fstream>
#include <iterator>
#include <system_error>
#include <vector>

#ifdef __APPLE__
#include <cstdint>
#include <mach-o/dyld.h>
#endif

namespace euxis::cli {
namespace {

namespace fs = std::filesystem;

constexpr std::string_view kStamp = ".euxis-seeded-version";

auto has_playbooks(const fs::path& data) -> bool {
    std::error_code ec;
    return fs::is_directory(data / "config" / "playbooks", ec);
}

auto read_stamp(const fs::path& data) -> std::optional<std::string> {
    std::ifstream in{data / kStamp};
    if (!in)
        return std::nullopt;
    return std::string{std::istreambuf_iterator<char>{in}, {}};
}

// First run (no playbooks yet), or an upgrade of a folder euxis seeded.
auto needs_seed(const fs::path& data, std::string_view version) -> bool {
    if (auto stamp = read_stamp(data))
        return *stamp != version;
    return !has_playbooks(data);
}

// A regular file, not a symlink to one.
auto is_plain_file(const fs::directory_entry& entry) -> bool {
    std::error_code ec;
    return !entry.is_symlink(ec) && entry.is_regular_file(ec);
}

// Copy `file` (under `shipped`) to the same place under `data` unless
// something is there. Returns whether it copied. lexically_relative,
// because fs::relative resolves symlinks and could leave `data`.
auto copy_if_missing(const fs::path& file, const fs::path& shipped, const fs::path& data)
    -> std::expected<bool, std::string> {
    const auto to = data / file.lexically_relative(shipped);
    std::error_code ec;
    if (fs::exists(fs::symlink_status(to, ec)))
        return false;
    fs::create_directories(to.parent_path(), ec);
    if (!ec)
        fs::copy_file(file, to, fs::copy_options::skip_existing, ec);
    if (ec)
        return std::unexpected(to.string() + ": " + ec.message());
    return true;
}

// Every plain file under `dir`.
auto plain_files(const fs::path& dir) -> std::expected<std::vector<fs::path>, std::string> {
    std::error_code ec;
    std::vector<fs::path> files;
    const fs::recursive_directory_iterator end;
    for (fs::recursive_directory_iterator it(dir, ec); !ec && it != end; it.increment(ec)) {
        if (is_plain_file(*it))
            files.push_back(it->path());
    }
    if (ec)
        return std::unexpected(dir.string() + ": " + ec.message());
    return files;
}

// Every plain file of `shipped` missing from `data`.
auto copy_missing(const fs::path& shipped, const fs::path& data)
    -> std::expected<std::size_t, std::string> {
    auto files = plain_files(shipped);
    if (!files)
        return std::unexpected(files.error());
    std::size_t copied = 0;
    for (const auto& file : *files) {
        auto done = copy_if_missing(file, shipped, data);
        if (!done)
            return std::unexpected(done.error());
        copied += *done ? 1U : 0U;
    }
    return copied;
}

}  // namespace

auto executable_path() -> fs::path {
    std::error_code ec;
#ifdef __linux__
    return fs::read_symlink("/proc/self/exe", ec);
#elif defined(__APPLE__)
    std::array<char, 4096> buf{};
    auto size = static_cast<std::uint32_t>(buf.size());
    if (_NSGetExecutablePath(buf.data(), &size) != 0)
        return {};
    return fs::canonical(fs::path{buf.data()}, ec);
#else
    return {};
#endif
}

auto find_shipped_data(const fs::path& exe) -> std::optional<fs::path> {
    if (exe.empty())
        return std::nullopt;
    const auto dir = exe.parent_path();
    for (const auto& candidate :
         {dir.parent_path() / "share" / "euxis" / "data", dir / "share" / "euxis" / "data"}) {
        if (has_playbooks(candidate))
            return candidate.lexically_normal();
    }
    return std::nullopt;
}

auto seed_data(const fs::path& shipped, const fs::path& data, std::string_view version)
    -> std::expected<SeedResult, std::string> {
    if (!needs_seed(data, version))
        return SeedResult{};
    auto copied = copy_missing(shipped, data);
    if (!copied)
        return std::unexpected(copied.error());
    std::ofstream stamp{data / kStamp, std::ios::trunc};
    stamp << version;
    stamp.close();
    if (!stamp)
        return std::unexpected((data / kStamp).string() + ": cannot write");
    return SeedResult{.copied = *copied};
}

}  // namespace euxis::cli
