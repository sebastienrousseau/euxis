// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief What the CI environment says about the code being scanned.
#pragma once

namespace euxis::cli {

/// The run is CI for a pull or merge request from a fork, whose code
/// the maintainers have not accepted: GitHub Actions (the event's head
/// repository is not the base; an unreadable pull-request event counts
/// as a fork), GitLab (the source project is not the target),
/// Azure Pipelines (SYSTEM_PULLREQUEST_ISFORK) or Jenkins (CHANGE_FORK).
[[nodiscard]] auto pull_request_from_fork() -> bool;

}  // namespace euxis::cli
