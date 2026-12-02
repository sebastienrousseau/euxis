// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief HTTP requests whose response size is capped (audit S12).
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <httplib.h>
#include <string>

namespace euxis::network {

struct HttpReply {
    int status{0};
    std::string body;
};

struct HttpFailure {
    bool too_large{false};  ///< the response passed the cap and was cut off
    std::string message;
};

/// Send `req` through `client` and keep at most `max_bytes` of the
/// response body: a larger one is cut off mid-transfer and reported as
/// too_large, never buffered whole.
inline auto capped_send(httplib::Client& client, httplib::Request req, std::size_t max_bytes)
    -> std::expected<HttpReply, HttpFailure> {
    std::string received;
    bool too_large = false;
    req.content_receiver = [&](const char* data, std::size_t len, std::uint64_t, std::uint64_t) {
        too_large = received.size() + len > max_bytes;
        if (!too_large)
            received.append(data, len);
        return !too_large;
    };
    auto res = client.send(req);
    if (too_large)
        return std::unexpected(
            HttpFailure{true, "response larger than " + std::to_string(max_bytes) + " bytes"});
    if (!res)
        return std::unexpected(HttpFailure{false, httplib::to_string(res.error())});
    return HttpReply{res->status, std::move(received)};
}

inline auto capped_post(httplib::Client& client, const std::string& path, const std::string& body,
                        const std::string& content_type, std::size_t max_bytes,
                        const httplib::Headers& headers = {})
    -> std::expected<HttpReply, HttpFailure> {
    httplib::Request req;
    req.method = "POST";
    req.path = path;
    req.headers = headers;
    req.body = body;
    req.set_header("Content-Type", content_type);
    return capped_send(client, std::move(req), max_bytes);
}

inline auto capped_get(httplib::Client& client, const std::string& path, std::size_t max_bytes)
    -> std::expected<HttpReply, HttpFailure> {
    httplib::Request req;
    req.method = "GET";
    req.path = path;
    return capped_send(client, std::move(req), max_bytes);
}

}  // namespace euxis::network
