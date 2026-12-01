// SPDX-License-Identifier: AGPL-3.0-only
#include "euxis/cli/surface_args.hpp"

#include "euxis/cli/exit_codes.hpp"

#include <algorithm>
#include <array>
#include <print>

namespace euxis::cli::cmd {
namespace {

// Flags forwarded to the playbook verbatim, without a value.
constexpr std::array<std::string_view, 4> kPassthroughSwitches{"--ci", "--json", "--fix",
                                                               "--run-verifiers"};

// The value after args[i], when there is one that is not itself a flag.
auto next_value(const std::vector<std::string>& args, size_t i) -> const std::string* {
    return (i + 1 < args.size() && !args[i + 1].starts_with("-")) ? &args[i + 1] : nullptr;
}

// Consume --policy [path] or --format <value> at args[i].
auto consume_valued_flag(const std::vector<std::string>& args, size_t& i,
                         std::vector<std::string>& out) -> std::expected<bool, std::string> {
    const std::string& flag = args[i];
    out.push_back(flag);
    if (const auto* value = next_value(args, i)) {
        out.push_back(*value);
        ++i;
        return true;
    }
    if (flag == "--format")
        return std::unexpected("--format needs a value (sarif)");
    return true;
}

// Consume the flag at args[i] (and its value) into `out`. Returns false
// for a flag this surface does not know.
auto consume_flag(const std::vector<std::string>& args, size_t& i, std::vector<std::string>& out)
    -> std::expected<bool, std::string> {
    const auto& flag = args[i];
    if (std::ranges::find(kPassthroughSwitches, flag) != kPassthroughSwitches.end()) {
        out.push_back(flag);
        return true;
    }
    if (flag != "--policy" && flag != "--format")
        return false;
    return consume_valued_flag(args, i, out);
}

}  // namespace

// Target (the one positional) and flags forwarded to the playbook.
// Mode-like flags in `mode_flags` are accepted and left to the caller.
// Unknown flags and extra positionals are usage errors (exit 64).
auto parse_common(const std::vector<std::string>& args, const std::vector<std::string>& mode_flags)
    -> std::expected<ParsedArgs, std::string> {
    ParsedArgs result;
    for (size_t i = 0; i < args.size(); ++i) {
        const auto& a = args[i];
        if (std::ranges::find(mode_flags, a) != mode_flags.end())
            continue;
        if (!a.starts_with("-")) {
            if (!result.target.empty())
                return std::unexpected("unexpected argument '" + a + "' (one target only)");
            result.target = a;
            continue;
        }
        auto known = consume_flag(args, i, result.passthrough);
        if (!known)
            return std::unexpected(known.error());
        if (!*known)
            return std::unexpected("unknown flag '" + a + "'");
    }
    return result;
}

// check's verification mode (the last mode flag wins) and --enrich.
auto check_mode(const std::vector<std::string>& args) -> std::pair<std::string, bool> {
    std::string mode = "standard";
    for (const auto& a : args) {
        if (a == "--triage")
            mode = "flash";
        else if (a == "--standard" || a == "--forensic")
            mode = a.substr(2);
    }
    return {mode, std::ranges::find(args, "--enrich") != args.end()};
}

// Print a usage error for `command` and return the usage exit code.
auto usage_error(std::string_view command, const std::string& message) -> int {
    std::println(stderr, "euxis {}: {}. Run 'euxis {} --help'.", command, message, command);
    return to_int(ExitCode::Usage);
}

}  // namespace euxis::cli::cmd
