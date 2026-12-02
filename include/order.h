#pragma once
#include "types.h"
#include <optional>

namespace exchange
{
    struct Order
    {
        OrderId id;

        ClientId client_id;
        ClientRequestId client_request_id;

        InstrumentId instrument_id;

        OrderSide side;
        OrderType type;

        std::optional<Price> limit_price;

        Quantity original_quantity;
        Quantity remaining_quantity;

        OrderStatus status;

        EventSequence priority_sequence;
    };

}