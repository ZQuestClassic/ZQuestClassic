#pragma once

#include <string>

enum class WebSocketStatus
{
    Connecting,
    Open,
    Closing,
    Closed,
};

enum class WebSocketMessageType
{
    None,
    Text,
    Binary,
};

int websocket_pool_connect(std::string url, std::string& err);
void websocket_pool_send(int connection_id, WebSocketMessageType type, const std::string& message);
bool websocket_pool_has_message(int connection_id);
std::pair<WebSocketMessageType, std::string> websocket_pool_receive(int connection_id);
WebSocketStatus websocket_pool_status(int connection_id);
std::string websocket_pool_error(int connection_id);
// Starts closing the connection. Messages it already received can still be read.
void websocket_pool_close(int connection_id);
// Closes the connection if needed, and forgets it. Its id can't be used after this.
void websocket_pool_release(int connection_id);
void websocket_pool_destroy();
