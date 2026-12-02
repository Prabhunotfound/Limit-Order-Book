
#pragma once

#include "order.h"
#include "types.h"

#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>

namespace exchange
{

    enum class OrderModificationResult
    {
        Modified,
        Removed,
        Rejected
    };

    class OrderBook
    {
    private:
        using OrderQueue = std::list<Order>;

        struct PriceLevel
        {
            OrderQueue orders;
            Quantity total_quantity{0};
        };

        using BidLevels =
            std::map<Price, PriceLevel, std::greater<Price>>;

        using AskLevels =
            std::map<Price, PriceLevel, std::less<Price>>;

        struct OrderLocation
        {
            OrderSide side;
            Price price;
            OrderQueue::iterator order_iterator;
        };

        BidLevels bids_;
        AskLevels asks_;

        std::unordered_map<OrderId, OrderLocation> order_index_;

    public:
        OrderBook() = default;

        bool add_order(Order order);
        bool remove_order(OrderId order_id);

        Order *find_order(OrderId order_id);
        const Order *find_order(OrderId order_id) const;

        Order *best_order(OrderSide side);
        const Order *best_order(OrderSide side) const;

        bool reduce_order_quantity(OrderId order_id, Quantity quantity);

        OrderModificationResult modify_order(
            OrderId order_id,
            Price new_price,
            Quantity new_total_quantity,
            EventSequence new_priority_sequence);

        std::optional<Price> best_bid_price() const;
        std::optional<Price> best_ask_price() const;

        bool empty() const;
        std::size_t size() const;
    };

}
