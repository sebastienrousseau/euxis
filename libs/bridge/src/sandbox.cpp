// SPDX-License-Identifier: AGPL-3.0-only
#include "euxis/bridge/sandbox.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <string_view>
#include <system_error>

namespace euxis::bridge {
namespace {

namespace fs = std::filesystem;

// Passed on from euxis's environment, and nothing else.
constexpr std::array<std::string_view, 6> kInherited{"PATH",   "HOME", "LANG",
                                                     "LC_ALL", "TERM", "TMPDIR"};

// Never set for a skill: loader, interpreter and shell start-up hooks.
constexpr std::array<std::string_view, 16> kDenied{"LD_PRELOAD",
                                                   "LD_LIBRARY_PATH",
                                                   "LD_AUDIT",
                                                   "GLIBC_TUNABLES",
                                                   "DYLD_INSERT_LIBRARIES",
                                                   "DYLD_LIBRARY_PATH",
                                                   "NODE_OPTIONS",
                                                   "PYTHONPATH",
                                                   "PYTHONSTARTUP",
                                                   "PYTHONHOME",
                                                   "BASH_ENV",
                                                   "ENV",
                                                   "PATH",
                                                   "HOME",
                                                   "USER",
                                                   "SHELL"};

// Read-only system folders a runtime needs inside the jail.
constexpr std::array<std::string_view, 4> kSystemDirs{"/usr", "/bin", "/lib", "/lib64"};

auto name_of(std::string_view var) -> std::string_view {
    return var.substr(0, var.find('='));
}

auto denied(std::string_view name) -> bool {
    return std::ranges::find(kDenied, name) != kDenied.end();
}

// `program`'s install prefix (the folder above its bin/) when it is not
// under one of the system folders.
auto runtime_prefix(const fs::path& program) -> fs::path {
    const auto text = program.string();
    for (const auto dir : kSystemDirs)
        if (text.starts_with(std::string{dir} + "/"))
            return {};
    return program.parent_path().parent_path();
}

void add_mount(std::vector<std::string>& args, const char* flag, const fs::path& path) {
    args.emplace_back(flag);
    args.push_back(path.string());
}

void add_system_mounts(std::vector<std::string>& args, const fs::path& program) {
    std::error_code ec;
    for (const auto dir : kSystemDirs)
        if (fs::exists(dir, ec))
            add_mount(args, "-R", fs::path{dir});
    if (const auto prefix = runtime_prefix(program); !prefix.empty())
        add_mount(args, "-R", prefix);
}

// The allowlisted variables of euxis's own environment.
auto inherited_environment() -> std::vector<std::string> {
    std::vector<std::string> env;
    for (const auto name : kInherited) {
        const std::string key{name};
        if (const char* value = std::getenv(key.c_str()))
            env.push_back(key + "=" + value);
    }
    return env;
}

}  // namespace

auto child_environment(const std::vector<std::string>& skill_vars) -> std::vector<std::string> {
    auto env = inherited_environment();
    for (const auto& var : skill_vars)
        if (var.find('=') != std::string::npos && !denied(name_of(var)))
            env.push_back(var);
    return env;
}

auto envp_for(const std::vector<std::string>& skill_vars) -> ChildEnvironment {
    ChildEnvironment child{child_environment(skill_vars), {}};
    for (auto& var : child.storage)
        child.pointers.push_back(var.data());
    child.pointers.push_back(nullptr);
    return child;
}

auto nsjail_arguments(const SkillExecutionPolicy& policy, const fs::path& skill_dir,
                      const fs::path& program, const fs::path& entrypoint,
                      const std::vector<std::string>& env) -> std::vector<std::string> {
    std::vector<std::string> args{"nsjail",
                                  "--mode",
                                  "o",
                                  "--quiet",
                                  "--time_limit",
                                  std::to_string(policy.resources.timeout_seconds),
                                  "--rlimit_as",
                                  std::to_string(policy.resources.memory_mb)};
    // nsjail mounts in argument order: the private /tmp goes first, so a
    // skill folder or install prefix under /tmp is bound on top of it
    // instead of being hidden by it.
    add_mount(args, "-T", "/tmp");
    add_system_mounts(args, program);
    add_mount(args, policy.filesystem.read_only ? "-R" : "-B", skill_dir);
    add_mount(args, "--cwd", skill_dir);
    // nsjail gives the jail its own, empty network namespace by default;
    // --disable_clone_newnet shares the host's.
    if (!policy.network.deny_all)
        args.emplace_back("--disable_clone_newnet");
    for (const auto& var : env)
        add_mount(args, "--env", var);
    args.insert(args.end(), {"--", program.string(), entrypoint.string()});
    return args;
}

auto resolve_program(const std::string& name) -> fs::path {
    if (fs::path{name}.is_absolute())
        return name;
    const char* path = std::getenv("PATH");
    std::string_view dirs = path == nullptr ? "/usr/bin:/bin" : path;
    std::error_code ec;
    while (!dirs.empty()) {
        const auto dir = dirs.substr(0, dirs.find(':'));
        if (const auto candidate = fs::path{dir} / name; !dir.empty() && fs::exists(candidate, ec))
            return candidate;
        dirs.remove_prefix(std::min(dirs.size(), dir.size() + 1));
    }
    return {};
}

}  // namespace euxis::bridge
