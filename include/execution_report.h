#pragma once
#include "types.h"
#include <optional>
#include <string>

namespace exchange
{

    struct ExecutionReport
    {
        OrderId order_id;

        ClientId client_id;
        ClientRequestId client_request_id;

        OrderEventType event_type;
        std::optional<OrderStatus> order_status;

        Quantity last_fill_quantity;
        Quantity cumulative_filled_quantity;
        Quantity leaves_quantity;

        std::optional<TradeId> trade_id;
        std::optional<Price> last_fill_price;

        std::string reason;

        EventSequence event_sequence;
    };

}