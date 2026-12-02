// SPDX-License-Identifier: AGPL-3.0-only
#include "euxis/cli/ci_env.hpp"

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>

namespace euxis::cli {
namespace {

auto env(const char* name) -> std::string_view {
    const char* value = std::getenv(name);
    return value == nullptr ? std::string_view{} : std::string_view{value};
}

auto repo_name(const nlohmann::json& pull_request, const char* side) -> std::string {
    const auto* repo = pull_request.contains(side) ? &pull_request[side] : nullptr;
    if (repo == nullptr || !repo->contains("repo") || !(*repo)["repo"].is_object())
        return {};
    return (*repo)["repo"].value("full_name", "");
}

// GitHub Actions: compare the event's head and base repositories. A
// deleted fork has no head repository; an unreadable event is a fork.
auto github_fork() -> bool {
    if (env("GITHUB_ACTIONS").empty() || !env("GITHUB_EVENT_NAME").starts_with("pull_request"))
        return false;
    std::ifstream in{std::string{env("GITHUB_EVENT_PATH")}};
    const auto event = nlohmann::json::parse(in, nullptr, /*allow_exceptions=*/false);
    if (!event.is_object() || !event.contains("pull_request"))
        return true;
    const auto head = repo_name(event["pull_request"], "head");
    return head.empty() || head != repo_name(event["pull_request"], "base");
}

auto gitlab_fork() -> bool {
    const auto source = env("CI_MERGE_REQUEST_SOURCE_PROJECT_ID");
    return !source.empty() && source != env("CI_MERGE_REQUEST_PROJECT_ID");
}

auto azure_fork() -> bool {
    const auto value = env("SYSTEM_PULLREQUEST_ISFORK");
    return value == "True" || value == "true";
}

}  // namespace

auto pull_request_from_fork() -> bool {
    return github_fork() || gitlab_fork() || azure_fork() || !env("CHANGE_FORK").empty();
}

}  // namespace euxis::cli
