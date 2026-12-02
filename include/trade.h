#pragma once
#include "types.h"

namespace exchange
{
    struct Trade
    {
        TradeId id;

        InstrumentId instrument_id;

        OrderId buy_order_id;
        OrderId sell_order_id;

        Price execution_price;
        Quantity executed_quantity;

        EventSequence event_sequence;
    };

}