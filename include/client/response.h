
#ifndef CLIENT_RESPONSE_H
#define CLIENT_RESPONSE_H

#include <cstdint>
#include <string>
#include <variant>

namespace client
{

    struct OrderReport
    {
        std::uint64_t order_id;
        std::uint64_t client_id;
        std::uint64_t request_id;

        std::string event;
        std::string status;

        std::uint64_t last_fill_quantity;
        std::uint64_t cumulative_filled_quantity;
        std::uint64_t leaves_quantity;

        std::string trade_id;
        std::string fill_price;
        std::uint64_t event_sequence;
        std::string reason;
    };

    struct TradeNotification
    {
        std::uint64_t trade_id;
        std::uint32_t instrument_id;
        std::uint64_t buy_order_id;
        std::uint64_t sell_order_id;
        std::int64_t execution_price;
        std::uint64_t executed_quantity;
        std::uint64_t event_sequence;
    };

    using ServerMessage = std::variant<OrderReport, TradeNotification>;

    ServerMessage parse_server_message(const std::string &message);

    void display_server_message(const ServerMessage &message);

}

#endif