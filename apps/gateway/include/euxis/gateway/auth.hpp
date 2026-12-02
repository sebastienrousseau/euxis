#pragma once

#include "euxis/gateway/websocket.hpp"

#include <nlohmann/json.hpp>

#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace euxis::gateway {

struct AuthError {
    int status_code;
    std::string message;
};

/// Verify HMAC-SHA256 signature.
[[nodiscard]] auto verify_hmac(const std::string& payload,
                               const std::string& signature,
                               const std::string& secret)
    -> std::expected<bool, AuthError>;

/// Verify bearer token.
[[nodiscard]] auto verify_bearer_token(const std::string& token,
                                       const std::string& expected)
    -> std::expected<bool, AuthError>;

/// gateway.auth.token.value from the config, or empty.
[[nodiscard]] auto configured_auth_token(const nlohmann::json& raw) -> std::string;

/// Why `token` cannot protect the gateway: empty, an unexpanded
/// "${...}" placeholder (the shipped config has one), or shorter than
/// 16 characters. nullopt when it can.
[[nodiscard]] auto auth_token_problem(const std::string& token) -> std::optional<std::string>;

/// Who may open a WebSocket connection.
struct WsPolicy {
    std::string token;
    bool allow_query_param{false};             ///< gateway.auth.token.allow_query_param
    std::vector<std::string> allowed_origins;  ///< gateway.allowed_origins
};

[[nodiscard]] auto configured_ws_policy(const nlohmann::json& raw) -> WsPolicy;

/// A reason to refuse the connection, or nullopt: the token must come
/// as "Authorization: Bearer <token>" (or ?token= when allowed), and a
/// browser's Origin (http, https or "null") must be in allowed_origins.
[[nodiscard]] auto admit_websocket(const WsHandshake& handshake, const WsPolicy& policy)
    -> std::optional<std::string>;

} // namespace euxis::gateway
