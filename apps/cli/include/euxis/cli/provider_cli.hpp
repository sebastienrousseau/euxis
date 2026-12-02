// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief How euxis runs a provider's own CLI (claude, gemini, opencode,
///        aider, sgpt, kiro) on a prompt built from a scanned repository.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace euxis::cli {

struct CliInvocation {
    std::string binary;
    std::vector<std::string> args;
};

/// The command for `prompt`. The prompt follows `--` or is the value of
/// an `--option=` argument, so one that starts with `-` is never read as
/// a flag, and each CLI runs with read-only tools and without the
/// scanned repository's own agent settings. nullopt for an unknown
/// provider.
[[nodiscard]] auto cli_invocation(const std::string& provider, const std::string& prompt)
    -> std::optional<CliInvocation>;

/// `invocation` run through `env -u NAME ... TMPDIR=<scratch>`, which
/// removes every variable of the current environment except the
/// allowlist (PATH, HOME, locale, XDG directories, proxies, CA bundles,
/// tool managers' MISE_*) and `keep`, and points temporary files at
/// `scratch`. Only names and the scratch path reach the argument list.
[[nodiscard]] auto with_minimal_environment(const CliInvocation& invocation,
                                            const std::vector<std::string>& keep,
                                            const std::string& scratch) -> CliInvocation;

/// `invocation` run with `dir` as its working directory, through
/// /bin/sh with a fixed script that takes `dir` and the command as
/// positional arguments, so neither is ever parsed as shell code.
[[nodiscard]] auto run_in(const CliInvocation& invocation, const std::string& dir) -> CliInvocation;

/// Whether the provider's agents read the scanned repository's files
/// (claude, with read-only tools) and so run in its directory. Every
/// other CLI runs in the scratch directory and sees only the prompt,
/// so the repository's own config files (.aider.conf.yml, .env,
/// .gemini/, opencode.json) are never loaded.
[[nodiscard]] auto reads_repository(const std::string& provider) -> bool;

/// with_minimal_environment(), and run_in(scratch) unless the provider
/// reads the repository: how every provider CLI is run.
[[nodiscard]] auto isolated(const std::string& provider, const CliInvocation& invocation,
                            const std::vector<std::string>& keep, const std::string& scratch)
    -> CliInvocation;

/// A fresh, empty directory for one provider call, removed with its
/// contents when destroyed. path() is empty if it could not be made.
class ScratchDir {
   public:
    ScratchDir();
    ~ScratchDir();
    ScratchDir(const ScratchDir&) = delete;
    ScratchDir& operator=(const ScratchDir&) = delete;
    ScratchDir(ScratchDir&&) = delete;
    ScratchDir& operator=(ScratchDir&&) = delete;
    [[nodiscard]] auto path() const -> const std::string& { return path_; }

   private:
    std::string path_;
};

}  // namespace euxis::cli
