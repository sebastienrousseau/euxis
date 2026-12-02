// SPDX-License-Identifier: AGPL-3.0-only
#include "euxis/cli/surface_args.hpp"

#include "euxis/cli/exit_codes.hpp"

#include <algorithm>
#include <array>
#include <print>

namespace euxis::cli::cmd {
namespace {

// Flags forwarded to the playbook verbatim, without a value.
constexpr std::array<std::string_view, 2> kPassthroughSwitches{"--ci", "--run-verifiers"};

// The value after args[i], when there is one that is not itself a flag.
auto next_value(const std::vector<std::string>& args, size_t i) -> const std::string* {
    return (i + 1 < args.size() && !args[i + 1].starts_with("-")) ? &args[i + 1] : nullptr;
}

// Where the path of an output flag goes; null for any other flag.
auto output_path(CiOutputs& outputs, std::string_view flag) -> std::string* {
    if (flag == "--sarif")
        return &outputs.sarif;
    if (flag == "--sbom")
        return &outputs.sbom;
    return flag == "--evidence" ? &outputs.evidence : nullptr;
}

// Consume --sarif, --sbom, --evidence or --fail-on and its value at
// args[i]. Returns false for any other flag.
auto consume_output_flag(const std::vector<std::string>& args, size_t& i, CiOutputs& outputs)
    -> std::expected<bool, std::string> {
    const auto& flag = args[i];
    auto* path = output_path(outputs, flag);
    if (path == nullptr && flag != "--fail-on")
        return false;
    const auto* value = next_value(args, i);
    if (value == nullptr)
        return std::unexpected(flag + " needs a value");
    ++i;
    if (path != nullptr) {
        *path = *value;
        return true;
    }
    outputs.fail_on = parse_fail_on(*value);
    if (!outputs.fail_on)
        return std::unexpected("--fail-on takes critical, high, medium, low, info or none");
    return true;
}

// Consume the flag at args[i] (and its value) into `result`. Returns
// false for a flag this surface does not know.
auto consume_flag(const std::vector<std::string>& args, size_t& i, ParsedArgs& result)
    -> std::expected<bool, std::string> {
    const auto& flag = args[i];
    if (flag == "--help" || flag == "-h") {
        result.help = true;
        return true;
    }
    if (std::ranges::find(kPassthroughSwitches, flag) != kPassthroughSwitches.end()) {
        result.passthrough.push_back(flag);
        return true;
    }
    if (flag != "--policy")
        return consume_output_flag(args, i, result.outputs);
    result.passthrough.push_back(flag);  // --policy [path]
    if (const auto* path = next_value(args, i)) {
        result.passthrough.push_back(*path);
        ++i;
    }
    return true;
}

// Consume args[i] (and the value after a flag) into `result`.
auto consume_arg(const std::vector<std::string>& args, size_t& i, ParsedArgs& result)
    -> std::expected<void, std::string> {
    const auto& arg = args[i];
    if (!arg.starts_with("-")) {
        if (!result.target.empty())
            return std::unexpected("unexpected argument '" + arg + "' (one target only)");
        result.target = arg;
        return {};
    }
    auto known = consume_flag(args, i, result);
    if (!known)
        return std::unexpected(known.error());
    if (!*known)
        return std::unexpected("unknown flag '" + arg + "'");
    return {};
}

}  // namespace

// Target (the one positional) and flags forwarded to the playbook.
// Mode-like flags in `mode_flags` are accepted and left to the caller.
// Unknown flags and extra positionals are usage errors (exit 64).
auto parse_common(const std::vector<std::string>& args, const std::vector<std::string>& mode_flags)
    -> std::expected<ParsedArgs, std::string> {
    ParsedArgs result;
    for (size_t i = 0; i < args.size(); ++i) {
        if (std::ranges::find(mode_flags, args[i]) != mode_flags.end())
            continue;
        if (auto consumed = consume_arg(args, i, result); !consumed)
            return std::unexpected(consumed.error());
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
