// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief How a skill's process is confined (audit S5, S6).
#pragma once

#include "euxis/bridge/policy.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace euxis::bridge {

/// The environment a skill runs with: PATH, HOME, locale, TERM and
/// TMPDIR from euxis's own, then `skill_vars` ("NAME=value"), minus any
/// name on the deny list (loader, interpreter and shell hooks). Nothing
/// else of euxis's environment (API keys, CI tokens) is passed on.
[[nodiscard]] auto child_environment(const std::vector<std::string>& skill_vars)
    -> std::vector<std::string>;

/// child_environment() as an execve()-style array, built before fork()
/// so the child only assigns `environ`. `pointers` point into `storage`
/// and end with nullptr; moving the struct keeps them valid.
struct ChildEnvironment {
    std::vector<std::string> storage;
    std::vector<char*> pointers;
};
[[nodiscard]] auto envp_for(const std::vector<std::string>& skill_vars) -> ChildEnvironment;

/// The nsjail command that runs `program` (an absolute path) on
/// `entrypoint`. The jail has no chroot of the host: it sees read-only
/// binds of the system folders a runtime needs (/usr, /bin, /lib,
/// /lib64, plus `program`'s own install prefix when it lives elsewhere)
/// and of the skill folder (read-write only when the policy allows
/// writes), a private /tmp, and only `env`. With network.deny_all it
/// gets its own empty network namespace; otherwise the host network.
[[nodiscard]] auto nsjail_arguments(const SkillExecutionPolicy& policy,
                                    const std::filesystem::path& skill_dir,
                                    const std::filesystem::path& program,
                                    const std::filesystem::path& entrypoint,
                                    const std::vector<std::string>& env)
    -> std::vector<std::string>;

/// `name` resolved against PATH (or kept if already absolute); empty
/// when it cannot be found.
[[nodiscard]] auto resolve_program(const std::string& name) -> std::filesystem::path;

#ifdef __linux__
/// The executable `program` really runs, asked of the runtime itself
/// outside the jail (`sys.executable` when `python`, else node's
/// `process.execPath`). A version manager's shim on PATH (mise, asdf,
/// pyenv) re-dispatches through the manager and its configuration under
/// $HOME, which the jail hides, so the jail must run the real
/// interpreter. Returns `program` when the runtime cannot say.
[[nodiscard]] auto real_runtime(const std::filesystem::path& program, bool python)
    -> std::filesystem::path;
#endif

}  // namespace euxis::bridge
