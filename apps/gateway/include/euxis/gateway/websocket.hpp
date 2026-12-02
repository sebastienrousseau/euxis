/// @file
/// @brief Gateway websocket
#pragma once

#include <nlohmann/json.hpp>

#include <cstddef>
#include <functional>
#include <ixwebsocket/IXWebSocketHttpHeaders.h>
#include <ixwebsocket/IXWebSocketMessage.h>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace ix {
class WebSocketServer;
class WebSocket;
} // namespace ix

namespace euxis::gateway {

/// The opening request of a WebSocket connection; header names are
/// lower case.
struct WsHandshake {
    std::string uri;
    std::map<std::string, std::string> headers;
};

/// Decides whether a client may stay connected: a reason to refuse it,
/// or nullopt to admit it.
using WsAdmission = std::function<std::optional<std::string>(const WsHandshake&)>;

/// Messages larger than this close the connection unread (1 MiB).
inline constexpr std::size_t kDefaultMaxWsMessageBytes = 1024 * 1024;

using WsMessageHandler =
    std::function<nlohmann::json(const std::string& client_id,
                                  const nlohmann::json& message)>;

class WebSocketHub {
public:
 explicit WebSocketHub(int port = 8081, const std::string& host = "127.0.0.1");
 ~WebSocketHub();

 WebSocketHub(const WebSocketHub&) = delete;
 WebSocketHub& operator=(const WebSocketHub&) = delete;

 void set_message_handler(WsMessageHandler handler);
 /// Checked when a client connects; a refused client is closed
 /// before any of its messages is handled.
 void set_admission(WsAdmission admission);
 void set_max_message_bytes(std::size_t bytes);
 void start();
 void stop();

 void broadcast(const nlohmann::json& message);
 void send_to(const std::string& client_id, const nlohmann::json& message);

 [[nodiscard]] auto port() const -> int { return port_; }
 [[nodiscard]] auto client_count() const -> size_t;

private:
 void on_message(const std::string& client_id, const std::weak_ptr<ix::WebSocket>& ws_weak,
                 const ix::WebSocketMessagePtr& msg);
 void admit(const std::string& client_id, const std::shared_ptr<ix::WebSocket>& ws,
            const std::string& uri, const ix::WebSocketHttpHeaders& headers);
 void handle(const std::string& client_id, const std::shared_ptr<ix::WebSocket>& ws,
             const std::string& payload);

 int port_;
 std::string host_;
 std::unique_ptr<ix::WebSocketServer> server_;
 WsMessageHandler handler_;
 WsAdmission admission_;
 std::size_t max_message_bytes_{kDefaultMaxWsMessageBytes};
 mutable std::mutex clients_mutex_;
 std::unordered_map<std::string, std::shared_ptr<ix::WebSocket>> clients_;
};

} // namespace euxis::gateway
