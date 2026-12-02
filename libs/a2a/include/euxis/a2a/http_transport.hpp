/// @file
/// @brief HTTP implementation of the A2A transport protocol.
#pragma once

#include "agent_card.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

namespace euxis::a2a {

/// @brief Transport layer using HTTP for agent-to-agent communication.
/// Responses from a remote agent larger than this are refused (8 MiB).
inline constexpr std::size_t kMaxA2AResponseBytes = 8 * 1024 * 1024;

class HttpA2ATransport {
public:
    /// @brief Construct transport with a target base URL.
    explicit HttpA2ATransport(std::string base_url);

    /// @brief Send a JSON-RPC request over HTTP.
    auto send(std::string_view method, const nlohmann::json& params)
        -> std::expected<nlohmann::json, std::string>;

    /// @brief Attempt to discover an agent card at a URL.
    static auto discover(std::string_view url)
        -> std::expected<AgentCard, std::string>;

private:
    std::string base_url_;
};

} // namespace euxis::a2a
