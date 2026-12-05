#pragma once

#include "config.h"
#include "exchange_event.h"
#include "order.h"
#include "trade.h"

#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace exchange
{
    class Logger
    {
    private:
        std::ofstream orders_file_;
        std::ofstream trades_file_;
        std::ofstream exchange_file_;
        std::mutex mutex_;

        static std::string timestamp_ist();
        static std::string clean_field(const std::string &value);
        static const char *side_name(OrderSide side);
        static const char *type_name(OrderType type);
        static const char *event_name(OrderEventType event);

        static void open_log(std::ofstream &file, const std::filesystem::path &path,
                             const std::string &header);

    public:
        explicit Logger(const LoggingConfig &config);

        void log_event(const ExchangeEvent &event);

        void log_order(const Order &order, const ExecutionReport &report, bool has_order_context = true);
        void log_trade(const Trade &trade, ClientId buy_client_id, ClientId sell_client_id);
        void log_exchange(const std::string &level, const std::string &event);
    };
}
