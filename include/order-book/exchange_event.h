#pragma once

#include "execution_report.h"
#include "order.h"
#include "trade.h"

#include <variant>

namespace exchange
{
    struct OrderLogEvent
    {
        Order order;
        ExecutionReport report;
        bool has_order_context{true};
    };

    struct TradeLogEvent
    {
        Trade trade;
        ClientId buy_client_id;
        ClientId sell_client_id;
    };

    using ExchangeEvent = std::variant<OrderLogEvent, TradeLogEvent>;
}
