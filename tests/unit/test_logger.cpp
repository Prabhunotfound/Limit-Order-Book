#include "config.h"
#include "logger.h"
#include "matching_engine.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace
{
    bool contains(const std::string &text, const std::string &value)
    {
        return text.find(value) != std::string::npos;
    }

    std::string read_file(const std::filesystem::path &path)
    {
        std::ifstream file(path);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    exchange::Order make_order(exchange::OrderId id, exchange::ClientId client_id,
                               exchange::OrderSide side, exchange::Price price,
                               exchange::Quantity quantity)
    {
        return {id, client_id, id, 1, side, exchange::OrderType::Limit,
                price, quantity, quantity, exchange::OrderStatus::Open};
    }

    void test_matching_engine_events_reach_logs()
    {
        using namespace exchange;
        const std::filesystem::path directory = "build/debug/logger_test_logs";
        std::filesystem::remove_all(directory);

        LoggingConfig config;
        config.orders_log = directory / "orders.log";
        config.trades_log = directory / "trades.log";
        config.exchange_log = directory / "exchange.log";

        {
            Logger logger(config);
            MatchingEngine engine({1, "TEST", 1, 1});
            engine.set_event_handler([&logger](const ExchangeEvent &event)
                                     { logger.log_event(event); });

            engine.submit_order(make_order(101, 7, OrderSide::Buy, 12500, 10));
            engine.submit_order(make_order(102, 8, OrderSide::Sell, 12500, 4));
            engine.submit_order(make_order(103, 9, OrderSide::Buy, 12000, 2));
            engine.modify_order(103, 9, 5004, 12100, 3);
            engine.cancel_order(103, 9, 5005);
            engine.submit_order(make_order(104, 10, OrderSide::Sell, 0, 1));
            engine.cancel_order(101, 7, 5006);
        }

        const std::string orders = read_file(config.orders_log);
        const std::string trades = read_file(config.trades_log);

        if (!contains(orders, "ACCEPTED") || !contains(orders, "PARTIAL_FILL") ||
            !contains(orders, "CANCELLED") || !contains(orders, "MODIFIED") ||
            !contains(orders, "REJECTED") || !contains(orders, "12500") ||
            !contains(trades, "BUY_CLIENT") || !contains(trades, "101") ||
            !contains(trades, "102") || !contains(trades, "12500"))
            throw std::runtime_error("Matching-engine events were not fully written to logs");

        std::filesystem::remove_all(directory);
    }

    void test_config_reads_logging_switch_and_paths()
    {
        using namespace exchange;
        const std::filesystem::path path = "build/debug/logger_test.conf";
        {
            std::ofstream file(path);
            file << "[logging]\n"
                 << "enabled = false\n"
                 << "orders_log = test-output/orders.log\n"
                 << "trades_log = test-output/trades.log\n"
                 << "exchange_log = test-output/exchange.log\n";
        }

        const ExchangeConfig config = load_config(path);
        std::filesystem::remove(path);

        if (config.logging.enabled || config.logging.orders_log != "test-output/orders.log" ||
            config.logging.trades_log != "test-output/trades.log" ||
            config.logging.exchange_log != "test-output/exchange.log")
            throw std::runtime_error("Logging configuration was not loaded correctly");
    }
}

int main()
{
    try
    {
        test_matching_engine_events_reach_logs();
        std::cout << "[PASS] Matching-engine events automatically reach log files\n";
        test_config_reads_logging_switch_and_paths();
        std::cout << "[PASS] Logging configuration switch and paths are loaded\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "[FAIL] " << error.what() << '\n';
        return 1;
    }
}
