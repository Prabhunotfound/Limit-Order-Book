#pragma once
#include "types.h"
#include <string>

namespace exchange
{
    struct Instrument
    {
        InstrumentId id;
        std::string symbol;
        std::uint64_t tick_value_minor_units;

        Quantity quantity_step;
        Quantity minimum_order_quantity;
    };

}