#include "euxis/gateway/auth.hpp"

#include <algorithm>
#include <cstring>
#include <sodium.h>
#include <string>

namespace euxis::gateway {

auto verify_hmac(const std::string& payload,
                 const std::string& signature,
                 const std::string& secret)
    -> std::expected<bool, AuthError> {
    if (secret.empty())
        return std::unexpected(AuthError{401, "Missing HMAC secret"});

    unsigned char mac[crypto_auth_hmacsha256_BYTES];
    crypto_auth_hmacsha256_state state;
    crypto_auth_hmacsha256_init(
        &state,
        reinterpret_cast<const unsigned char*>(secret.data()),
        secret.size());
    crypto_auth_hmacsha256_update(
        &state,
        reinterpret_cast<const unsigned char*>(payload.data()),
        payload.size());
    crypto_auth_hmacsha256_final(&state, mac);

    // Convert to hex using libsodium (safe, no format specifier issues)
    char hex_buf[crypto_auth_hmacsha256_BYTES * 2 + 1];
    sodium_bin2hex(hex_buf, sizeof(hex_buf), mac, crypto_auth_hmacsha256_BYTES);
    std::string computed(hex_buf);

    // Constant-time compare
    if (signature.size() != computed.size())
        return std::unexpected(AuthError{401, "Invalid signature"});

    if (sodium_memcmp(signature.data(), computed.data(), computed.size()) != 0)
        return std::unexpected(AuthError{401, "Invalid signature"});

    return true;
}

auto verify_bearer_token(const std::string& token,
                         const std::string& expected)
    -> std::expected<bool, AuthError> {
    if (expected.empty())
        return std::unexpected(AuthError{500, "No auth token configured"});
    if (token.empty())
        return std::unexpected(AuthError{401, "Missing bearer token"});

    // Constant-time compare
    if (token.size() != expected.size() ||
        sodium_memcmp(token.data(), expected.data(), expected.size()) != 0)
        return std::unexpected(AuthError{401, "Invalid bearer token"});

    return true;
}

namespace {

constexpr std::size_t kMinTokenLength = 16;

auto string_at(const nlohmann::json& raw, const char* pointer) -> std::string {
    const nlohmann::json::json_pointer ptr{pointer};
    if (!raw.is_object() || !raw.contains(ptr) || !raw.at(ptr).is_string())
        return {};
    return raw.at(ptr).get<std::string>();
}

auto header(const WsHandshake& handshake, const std::string& name) -> std::string {
    auto it = handshake.headers.find(name);
    return it == handshake.headers.end() ? std::string{} : it->second;
}

auto query_token(const std::string& uri) -> std::string {
    const auto query = uri.find('?');
    if (query == std::string::npos)
        return {};
    for (auto pos = query + 1; pos < uri.size();) {
        const auto end = std::min(uri.find('&', pos), uri.size());
        if (uri.compare(pos, 6, "token=") == 0)
            return uri.substr(pos + 6, end - pos - 6);
        pos = end + 1;
    }
    return {};
}

auto presented_token(const WsHandshake& handshake, const WsPolicy& policy) -> std::string {
    const auto authorization = header(handshake, "authorization");
    if (authorization.starts_with("Bearer "))
        return authorization.substr(7);
    return policy.allow_query_param ? query_token(handshake.uri) : std::string{};
}

}  // namespace

auto configured_auth_token(const nlohmann::json& raw) -> std::string {
    return string_at(raw, "/gateway/auth/token/value");
}

auto auth_token_problem(const std::string& token) -> std::optional<std::string> {
    if (token.empty())
        return "gateway.auth.token.value is not set";
    if (token.find("${") != std::string::npos)
        return "gateway.auth.token.value is an unexpanded placeholder (" + token + ")";
    if (token.size() < kMinTokenLength)
        return "gateway.auth.token.value is shorter than 16 characters";
    return std::nullopt;
}

auto configured_ws_policy(const nlohmann::json& raw) -> WsPolicy {
    WsPolicy policy;
    policy.token = configured_auth_token(raw);
    const nlohmann::json::json_pointer query{"/gateway/auth/token/allow_query_param"};
    policy.allow_query_param = raw.is_object() && raw.contains(query) &&
                               raw.at(query).is_boolean() && raw.at(query).get<bool>();
    const nlohmann::json::json_pointer origins{"/gateway/allowed_origins"};
    if (raw.is_object() && raw.contains(origins) && raw.at(origins).is_array()) {
        for (const auto& origin : raw.at(origins))
            if (origin.is_string())
                policy.allowed_origins.push_back(origin.get<std::string>());
    }
    return policy;
}

auto admit_websocket(const WsHandshake& handshake, const WsPolicy& policy)
    -> std::optional<std::string> {
    // Browsers send an http(s) or "null" Origin; that is where cross-site
    // WebSocket hijacking comes from. Other clients still need the token.
    const auto origin = header(handshake, "origin");
    const bool browser =
        origin.starts_with("http://") || origin.starts_with("https://") || origin == "null";
    if (browser &&
        std::ranges::find(policy.allowed_origins, origin) == policy.allowed_origins.end())
        return "origin " + origin + " is not allowed";
    if (policy.token.empty() ||
        !verify_bearer_token(presented_token(handshake, policy), policy.token).has_value())
        return "authentication required";
    return std::nullopt;
}

} // namespace euxis::gateway
