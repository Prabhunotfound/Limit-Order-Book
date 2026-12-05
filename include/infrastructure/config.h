#pragma once

#include <filesystem>

namespace exchange
{
    struct LoggingConfig
    {
        bool enabled{true};
        std::filesystem::path orders_log{"logs/orders.log"};
        std::filesystem::path trades_log{"logs/trades.log"};
        std::filesystem::path exchange_log{"logs/exchange.log"};
    };

    struct ExchangeConfig
    {
        LoggingConfig logging;
    };

    ExchangeConfig load_config(const std::filesystem::path &path);
}
