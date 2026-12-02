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

/// `invocation` run through `env -u NAME ...`, which removes every
/// variable of the current environment except the allowlist (PATH,
/// HOME, locale, temp and XDG directories, proxies, CA bundles, tool
/// managers' MISE_*) and `keep`. Only names reach the argument list.
[[nodiscard]] auto with_minimal_environment(const CliInvocation& invocation,
                                            const std::vector<std::string>& keep) -> CliInvocation;

}  // namespace euxis::cli
