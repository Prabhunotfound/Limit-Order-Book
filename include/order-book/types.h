#pragma once
#include <cstdint>
namespace exchange
{

    using OrderId = std::uint64_t;
    using TradeId = std::uint64_t;
    using InstrumentId = std::uint32_t;

    using ClientId = std::uint64_t;
    using ClientRequestId = std::uint64_t;

    using EventSequence = std::uint64_t;

    using Price = std::int64_t;
    using Quantity = std::uint64_t;

    enum class OrderSide : std::uint8_t
    {
        Buy,
        Sell
    };

    enum class OrderType : std::uint8_t
    {
        Limit,
        Market
    };

    enum class OrderStatus : std::uint8_t
    {
        Open,
        PartiallyFilled,
        Filled,
        Cancelled
    };

    enum class OrderEventType : std::uint8_t
    {
        Accepted,
        Rejected,
        PartiallyFilled,
        Filled,
        Cancelled,
        Modified
    };
}