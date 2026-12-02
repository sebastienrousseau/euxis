// SPDX-License-Identifier: AGPL-3.0-only
#include "euxis/cli/provider_cli.hpp"

#include <algorithm>
#include <array>
#include <string_view>

extern char** environ;  // POSIX; no standard header declares it on every platform

namespace euxis::cli {
namespace {

// What a provider CLI needs to find itself, its login and the network.
constexpr std::array<std::string_view, 28> kAllowedEnvironment{"PATH",
                                                               "HOME",
                                                               "USER",
                                                               "LOGNAME",
                                                               "LANG",
                                                               "LC_ALL",
                                                               "LC_CTYPE",
                                                               "LC_MESSAGES",
                                                               "TERM",
                                                               "TZ",
                                                               "TMPDIR",
                                                               "XDG_CONFIG_HOME",
                                                               "XDG_DATA_HOME",
                                                               "XDG_CACHE_HOME",
                                                               "XDG_STATE_HOME",
                                                               "XDG_RUNTIME_DIR",
                                                               "SSL_CERT_FILE",
                                                               "SSL_CERT_DIR",
                                                               "NODE_EXTRA_CA_CERTS",
                                                               "REQUESTS_CA_BUNDLE",
                                                               "HTTP_PROXY",
                                                               "HTTPS_PROXY",
                                                               "NO_PROXY",
                                                               "http_proxy",
                                                               "https_proxy",
                                                               "no_proxy",
                                                               "CLAUDE_CONFIG_DIR",
                                                               "OLLAMA_HOST"};

auto allowed(std::string_view name, const std::vector<std::string>& keep) -> bool {
    return std::ranges::find(kAllowedEnvironment, name) != kAllowedEnvironment.end() ||
           name.starts_with("MISE_") || std::ranges::find(keep, name) != keep.end();
}

}  // namespace

// euxis never authenticates to Anthropic itself: the claude provider runs the
// user's Claude Code CLI, which uses its own logged-in session (the Keychain on
// macOS, ~/.claude on Linux); with_minimal_environment() removes any Anthropic
// key, so the CLI cannot fall back to one. Agents read the repository from the
// working directory, so the CLIs get read-only tools: claude reads, greps and
// globs, gemini plans, opencode's plan agent and aider's dry run edit nothing.
// The repository's own .claude settings and MCP servers are not loaded.
auto cli_invocation(const std::string& provider, const std::string& prompt)
    -> std::optional<CliInvocation> {
    if (provider == "claude") {
        return CliInvocation{"claude",
                             {"--model", "sonnet", "--permission-mode", "dontAsk", "--tools",
                              "Read,Grep,Glob", "--setting-sources", "user", "--strict-mcp-config",
                              "--no-session-persistence", "-p", "--", prompt}};
    }
    if (provider == "gemini")
        return CliInvocation{"gemini", {"--approval-mode", "plan", "--prompt=" + prompt}};
    if (provider == "opencode")
        return CliInvocation{"opencode", {"run", "--agent", "plan", "--", prompt}};
    if (provider == "aider") {
        return CliInvocation{
            "aider",
            {"--message=" + prompt, "--dry-run", "--no-git", "--no-auto-commits", "--light-mode"}};
    }
    if (provider == "sgpt")
        return CliInvocation{"sgpt", {"--", prompt}};
    if (provider == "kiro")
        return CliInvocation{"kiro", {"chat", "--", prompt}};
    return std::nullopt;
}

auto with_minimal_environment(const CliInvocation& invocation, const std::vector<std::string>& keep)
    -> CliInvocation {
    CliInvocation wrapped{"env", {}};
    for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
        const std::string_view var{*entry};
        const auto name = var.substr(0, var.find('='));
        if (!allowed(name, keep)) {
            wrapped.args.emplace_back("-u");
            wrapped.args.emplace_back(name);
        }
    }
    wrapped.args.push_back(invocation.binary);
    wrapped.args.insert(wrapped.args.end(), invocation.args.begin(), invocation.args.end());
    return wrapped;
}

}  // namespace euxis::cli
