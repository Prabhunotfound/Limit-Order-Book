
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

namespace exchange
{
    struct LoggingConfig
    {
        bool enabled{true};
        std::filesystem::path orders_log{"logs/orders.log"};
        std::filesystem::path trades_log{"logs/trades.log"};
        std::filesystem::path exchange_log{"logs/exchange.log"};
    };

    struct NetworkConfig
    {
        std::string host{"127.0.0.1"};
        std::uint16_t port{9000};
        int backlog{5};
        std::size_t max_message_size{4096};
    };

    struct ExchangeConfig
    {
        LoggingConfig logging;
        NetworkConfig network;
    };

    ExchangeConfig load_config(const std::filesystem::path &path);
}
