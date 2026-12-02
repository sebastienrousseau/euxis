#include "euxis/gateway/websocket.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cctype>
#include <ixwebsocket/IXWebSocketServer.h>

namespace euxis::gateway {

WebSocketHub::WebSocketHub(int port, const std::string& host)
    : port_(port), host_(host) {}

WebSocketHub::~WebSocketHub() { stop(); }

void WebSocketHub::set_message_handler(WsMessageHandler handler) {
    handler_ = std::move(handler);
}

void WebSocketHub::set_admission(WsAdmission admission) {
    admission_ = std::move(admission);
}
void WebSocketHub::set_max_message_bytes(std::size_t bytes) {
    max_message_bytes_ = bytes;
}

void WebSocketHub::start() {
    server_ = std::make_unique<ix::WebSocketServer>(port_, host_);

    server_->setOnConnectionCallback(
        [this](std::weak_ptr<ix::WebSocket> ws_weak,
               std::shared_ptr<ix::ConnectionState> state) {
            auto client_id = state->getId();
            auto ws = ws_weak.lock();
            if (!ws) return;
            ws->setOnMessageCallback(
                [this, client_id, ws_weak](const ix::WebSocketMessagePtr& msg) {
                    on_message(client_id, ws_weak, msg);
                });
        });

    auto res = server_->listen();
    if (!res.first) {
        spdlog::error("Failed to start WebSocket server on {}:{}: {}",
                       host_, port_, res.second);
        return;
    }
    server_->start();
    spdlog::info("WebSocket server started on {}:{}", host_, port_);
}

// A client joins clients_ only once admitted; only its messages are handled.
void WebSocketHub::on_message(const std::string& client_id,
                              const std::weak_ptr<ix::WebSocket>& ws_weak,
                              const ix::WebSocketMessagePtr& msg) {
    auto ws = ws_weak.lock();
    if (!ws)
        return;
    if (msg->type == ix::WebSocketMessageType::Open) {
        admit(client_id, ws, msg->openInfo.uri, msg->openInfo.headers);
    } else if (msg->type == ix::WebSocketMessageType::Close) {
        spdlog::info("WS client disconnected: {}", client_id);
        std::lock_guard lock(clients_mutex_);
        clients_.erase(client_id);
    } else if (msg->type == ix::WebSocketMessageType::Message) {
        handle(client_id, ws, msg->str);
    }
}

void WebSocketHub::admit(const std::string& client_id, const std::shared_ptr<ix::WebSocket>& ws,
                         const std::string& uri, const ix::WebSocketHttpHeaders& headers) {
    WsHandshake handshake{.uri = uri, .headers = {}};
    for (const auto& [name, value] : headers) {
        std::string lower = name;
        std::ranges::transform(lower, lower.begin(),
                               [](unsigned char c) { return std::tolower(c); });
        handshake.headers[lower] = value;
    }
    if (admission_) {
        if (auto refused = admission_(handshake)) {
            spdlog::warn("WS client {} refused: {}", client_id, *refused);
            ws->close(4401, *refused);
            return;
        }
    }
    std::lock_guard lock(clients_mutex_);
    clients_[client_id] = ws;
    spdlog::info("WS client connected: {}", client_id);
}

void WebSocketHub::handle(const std::string& client_id, const std::shared_ptr<ix::WebSocket>& ws,
                          const std::string& payload) {
    {
        std::lock_guard lock(clients_mutex_);
        if (!clients_.contains(client_id))
            return;  // not admitted
    }
    if (payload.size() > max_message_bytes_) {
        ws->close(1009, "message too big");
        return;
    }
    if (!handler_)
        return;
    auto request = nlohmann::json::parse(payload, nullptr, false);
    if (request.is_discarded()) {
        ws->send(R"({"error":"invalid_json","message":"Failed to parse message"})");
        return;
    }
    ws->send(handler_(client_id, request).dump());
}

void WebSocketHub::stop() {
    if (server_) {
        server_->stop();
        server_.reset();
    }
    std::lock_guard lock(clients_mutex_);
    clients_.clear();
}

void WebSocketHub::broadcast(const nlohmann::json& message) {
    auto payload = message.dump();

    // Snapshot client list under lock, then send without holding it
    std::vector<std::shared_ptr<ix::WebSocket>> snapshot;
    {
        std::lock_guard lock(clients_mutex_);
        snapshot.reserve(clients_.size());
        for (auto& [id, ws] : clients_) {
            if (ws) snapshot.push_back(ws);
        }
    }
    for (auto& ws : snapshot) {
        ws->send(payload);
    }
}

void WebSocketHub::send_to(const std::string& client_id,
                            const nlohmann::json& message) {
    std::lock_guard lock(clients_mutex_);
    auto it = clients_.find(client_id);
    if (it != clients_.end() && it->second) {
        it->second->send(message.dump());
    }
}

auto WebSocketHub::client_count() const -> size_t {
    std::lock_guard lock(clients_mutex_);
    return clients_.size();
}

} // namespace euxis::gateway
