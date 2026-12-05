#pragma once
#include "types.h"
#include <string>

namespace exchange
{
    struct Instrument
    {
        InstrumentId id;
        std::string symbol;
        Quantity quantity_step;
        Quantity minimum_order_quantity;
    };
}