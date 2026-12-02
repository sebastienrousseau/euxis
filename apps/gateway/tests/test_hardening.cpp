// SPDX-License-Identifier: AGPL-3.0-only
/// @file
/// @brief Gateway defaults (audit S8, S9): loopback bind, no start
///        without a real token, WebSocket clients authenticated and
///        Origin-checked when they connect, and a message-size cap.

#include "euxis/gateway/auth.hpp"
#include "euxis/gateway/config.hpp"
#include "euxis/gateway/main_entry.hpp"
#include "euxis/gateway/websocket.hpp"
#include "euxis/network/ws_client.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

namespace euxis::gateway {
namespace {

namespace fs = std::filesystem;

const std::string kToken = "a-real-token-0123456789";

TEST(GatewayDefaults, BindsLoopback) {
    EXPECT_EQ(GatewayConfig{}.host, "127.0.0.1");
    EXPECT_EQ(GatewayConfig::from_json(nlohmann::json::object()).host, "127.0.0.1");
}

// The documented keys (and the shipped config) are gateway.bind and
// gateway.port; top-level host and port still win.
TEST(GatewayDefaults, ReadsTheDocumentedBindAndPort) {
    const auto c =
        GatewayConfig::from_json({{"gateway", {{"bind", "127.0.0.2"}, {"port", 18789}}}});
    EXPECT_EQ(c.host, "127.0.0.2");
    EXPECT_EQ(c.port, 18789);
    EXPECT_EQ(
        GatewayConfig::from_json({{"host", "::1"}, {"gateway", {{"bind", "127.0.0.2"}}}}).host,
        "::1");
}

TEST(GatewayDefaults, TokenProblems) {
    EXPECT_TRUE(auth_token_problem(""));
    EXPECT_TRUE(auth_token_problem("${EUXIS_E2E_TOKEN}"));  // the shipped config's placeholder
    EXPECT_TRUE(auth_token_problem("short"));
    EXPECT_FALSE(auth_token_problem(kToken));
}

auto config_with_token(const fs::path& path, const std::string& token) -> fs::path {
    std::ofstream{path} << R"({"gateway":{"auth":{"token":{"value":")" << token << R"("}}}})";
    return path;
}

auto run_main(const fs::path& config) -> int {
    std::string arg0 = "euxis-gateway";
    std::string arg1 = config.string();
    char* argv[] = {arg0.data(), arg1.data()};
    return gateway_main(2, argv, /*start_server=*/false);
}

TEST(GatewayDefaults, RefusesToStartWithoutARealToken) {
    const auto dir = fs::temp_directory_path() / ("euxis_gw_" + std::to_string(::getpid()));
    fs::create_directories(dir);
    EXPECT_EQ(run_main(config_with_token(dir / "none.json", "")), 1);
    EXPECT_EQ(run_main(config_with_token(dir / "placeholder.json", "${EUXIS_E2E_TOKEN}")), 1);
    EXPECT_EQ(run_main(config_with_token(dir / "good.json", kToken)), 0);
    fs::remove_all(dir);
}

// ---- WebSocket admission ----

auto policy() -> WsPolicy {
    return WsPolicy{.token = kToken,
                    .allow_query_param = false,
                    .allowed_origins = {"https://console.example"}};
}

TEST(WsAdmission, NoTokenIsRefused) {
    EXPECT_TRUE(admit_websocket(WsHandshake{"/", {}}, policy()));
}

TEST(WsAdmission, BearerHeaderIsAdmitted) {
    EXPECT_FALSE(
        admit_websocket(WsHandshake{"/", {{"authorization", "Bearer " + kToken}}}, policy()));
}

TEST(WsAdmission, WrongTokenIsRefused) {
    EXPECT_TRUE(admit_websocket(WsHandshake{"/", {{"authorization", "Bearer nope-nope-nope-nope"}}},
                                policy()));
}

TEST(WsAdmission, QueryTokenOnlyWhenAllowed) {
    const WsHandshake hs{"/?token=" + kToken, {}};
    EXPECT_TRUE(admit_websocket(hs, policy()));
    auto allowing = policy();
    allowing.allow_query_param = true;
    EXPECT_FALSE(admit_websocket(hs, allowing));
}

// Cross-site WebSocket hijacking: a page elsewhere cannot connect, even
// carrying a valid token.
TEST(WsAdmission, ForeignOriginIsRefused) {
    const auto auth = std::make_pair(std::string{"authorization"}, "Bearer " + kToken);
    EXPECT_TRUE(
        admit_websocket(WsHandshake{"/", {auth, {"origin", "https://evil.example"}}}, policy()));
    EXPECT_FALSE(
        admit_websocket(WsHandshake{"/", {auth, {"origin", "https://console.example"}}}, policy()));
    EXPECT_TRUE(admit_websocket(WsHandshake{"/", {auth, {"origin", "null"}}}, policy()));
    // Non-browser clients send other origins; the token still decides.
    EXPECT_FALSE(
        admit_websocket(WsHandshake{"/", {auth, {"origin", "ws://127.0.0.1:8081"}}}, policy()));
}

// ---- the hub applies admission and the size cap ----

class HubHardening : public ::testing::Test {
   protected:
    static auto connect(int port, const std::string& query) -> euxis::network::WebSocketClient* {
        auto* client =
            new euxis::network::WebSocketClient("ws://127.0.0.1:" + std::to_string(port) + query);
        client->connect();
        for (int i = 0; i < 20 && !client->is_connected(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        return client;
    }
    static auto echo(WebSocketHub& hub) {
        hub.set_message_handler([](const std::string&, const nlohmann::json&) -> nlohmann::json {
            return {{"type", "pong"}};
        });
    }
};

TEST_F(HubHardening, RefusedClientGetsNoAnswer) {
    WebSocketHub hub(19931, "127.0.0.1");
    echo(hub);
    hub.set_admission([](const WsHandshake& hs) -> std::optional<std::string> {
        auto allowing = policy();
        allowing.allow_query_param = true;
        return admit_websocket(hs, allowing);
    });
    hub.start();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    std::unique_ptr<euxis::network::WebSocketClient> bad{
        connect(19931, "/?token=wrong-wrong-wrong")};
    if (bad->is_connected()) {
        EXPECT_FALSE(bad->send_and_wait({{"type", "ping"}}, 1).has_value());
    }
    std::unique_ptr<euxis::network::WebSocketClient> good{connect(19931, "/?token=" + kToken)};
    ASSERT_TRUE(good->is_connected());
    auto reply = good->send_and_wait({{"type", "ping"}}, 2);
    ASSERT_TRUE(reply.has_value());
    EXPECT_EQ((*reply)["type"], "pong");
    bad->disconnect();
    good->disconnect();
    hub.stop();
}

TEST_F(HubHardening, OversizedMessageIsNotHandled) {
    WebSocketHub hub(19932, "127.0.0.1");
    echo(hub);
    hub.set_max_message_bytes(64);
    hub.start();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    std::unique_ptr<euxis::network::WebSocketClient> client{connect(19932, "/")};
    ASSERT_TRUE(client->is_connected());
    auto reply = client->send_and_wait({{"type", "ping"}, {"pad", std::string(200, 'x')}}, 1);
    EXPECT_FALSE(reply.has_value() && (*reply)["type"] == "pong");
    client->disconnect();
    hub.stop();
}

}  // namespace
}  // namespace euxis::gateway
