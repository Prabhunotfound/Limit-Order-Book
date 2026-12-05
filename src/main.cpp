#include "config.h"
#include "logger.h"
#include "matching_engine.h"

#include <exception>
#include <iostream>
#include <memory>

namespace
{
    exchange::Order make_limit_order(exchange::OrderId id, exchange::ClientId client_id, exchange::OrderSide side, exchange::Price price, exchange::Quantity quantity)
    {
        return {id, client_id, id, 1, side, exchange::OrderType::Limit, price, quantity, quantity, exchange::OrderStatus::Open};
    }
}

int main()
{
    using namespace exchange;

    try
    {
        const ExchangeConfig config = load_config("config/exchange.conf");
        std::unique_ptr<Logger> logger;

        if (config.logging.enabled)
            logger = std::make_unique<Logger>(config.logging);

        std::cout << "========================================\n";
        std::cout << "     Mini Electronic Trading Exchange\n";
        std::cout << "========================================\n";
        std::cout << "Exchange initialization started.\n";
        std::cout << "Logging: " << (config.logging.enabled ? "enabled" : "disabled") << '\n';

        if (logger)
            logger->log_exchange("INFO", "Exchange started");

        Instrument instrument{1, "DEMO", 1, 1};
        MatchingEngine engine(instrument);

        if (logger)
            engine.set_event_handler([&logger](const ExchangeEvent &event)
                                     { logger->log_event(event); });

        engine.submit_order(make_limit_order(1, 101, OrderSide::Buy, 100, 10));
        engine.submit_order(make_limit_order(2, 202, OrderSide::Sell, 100, 4));
        engine.submit_order(make_limit_order(3, 303, OrderSide::Sell, 99, 3));
        engine.submit_order(make_limit_order(4, 404, OrderSide::Buy, 95, 5));
        engine.modify_order(4, 1, 5004, 96, 6);
        engine.cancel_order(1, 1, 5005);
        engine.cancel_order(4, 1, 5006);

        if (logger)
            logger->log_exchange("INFO", "Exchange stopped");

        std::cout << "Exchange demonstration completed.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Exchange startup/runtime error: " << error.what() << '\n';
        return 1;
    }
}
