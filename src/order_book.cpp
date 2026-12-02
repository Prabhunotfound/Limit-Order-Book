
#include "order_book.h"

#include <iterator>
#include <limits>
#include <utility>

namespace exchange
{

    bool OrderBook::add_order(Order order)
    {
        if (order.type != OrderType::Limit ||
            !order.limit_price.has_value() ||
            *order.limit_price <= 0 ||
            order.remaining_quantity == 0 ||
            order.original_quantity < order.remaining_quantity ||
            (order.status != OrderStatus::Open &&
             order.status != OrderStatus::PartiallyFilled) ||
            (order.side != OrderSide::Buy &&
             order.side != OrderSide::Sell) ||
            order_index_.contains(order.id))
        {
            return false;
        }

        const Price price = *order.limit_price;
        const Quantity quantity = order.remaining_quantity;

        if (order.side == OrderSide::Buy)
        {
            auto [level_it, inserted] = bids_.try_emplace(price);
            (void)inserted;

            PriceLevel &level = level_it->second;

            if (quantity >
                std::numeric_limits<Quantity>::max() - level.total_quantity)
            {
                if (level.orders.empty())
                {
                    bids_.erase(level_it);
                }

                return false;
            }

            level.orders.push_back(std::move(order));

            auto order_it = std::prev(level.orders.end());

            level.total_quantity += quantity;

            order_index_.emplace(
                order_it->id,
                OrderLocation{
                    OrderSide::Buy,
                    price,
                    order_it});
        }
        else
        {
            auto [level_it, inserted] = asks_.try_emplace(price);
            (void)inserted;

            PriceLevel &level = level_it->second;

            if (quantity >
                std::numeric_limits<Quantity>::max() - level.total_quantity)
            {
                if (level.orders.empty())
                {
                    asks_.erase(level_it);
                }

                return false;
            }

            level.orders.push_back(std::move(order));

            auto order_it = std::prev(level.orders.end());

            level.total_quantity += quantity;

            order_index_.emplace(
                order_it->id,
                OrderLocation{
                    OrderSide::Sell,
                    price,
                    order_it});
        }

        return true;
    }

    bool OrderBook::remove_order(OrderId order_id)
    {
        auto index_it = order_index_.find(order_id);

        if (index_it == order_index_.end())
        {
            return false;
        }

        const OrderLocation location = index_it->second;

        const Quantity remaining =
            location.order_iterator->remaining_quantity;

        if (location.side == OrderSide::Buy)
        {
            auto level_it = bids_.find(location.price);

            level_it->second.total_quantity -= remaining;

            level_it->second.orders.erase(
                location.order_iterator);

            if (level_it->second.orders.empty())
            {
                bids_.erase(level_it);
            }
        }
        else
        {
            auto level_it = asks_.find(location.price);

            level_it->second.total_quantity -= remaining;

            level_it->second.orders.erase(
                location.order_iterator);

            if (level_it->second.orders.empty())
            {
                asks_.erase(level_it);
            }
        }

        order_index_.erase(index_it);

        return true;
    }

    Order *OrderBook::find_order(OrderId order_id)
    {
        auto it = order_index_.find(order_id);

        if (it == order_index_.end())
        {
            return nullptr;
        }

        return &(*it->second.order_iterator);
    }

    const Order *OrderBook::find_order(OrderId order_id) const
    {
        auto it = order_index_.find(order_id);

        if (it == order_index_.end())
        {
            return nullptr;
        }

        return &(*it->second.order_iterator);
    }

    Order *OrderBook::best_order(OrderSide side)
    {
        if (side != OrderSide::Buy &&
            side != OrderSide::Sell)
        {
            return nullptr;
        }

        if (side == OrderSide::Buy)
        {
            if (bids_.empty())
            {
                return nullptr;
            }

            return &bids_.begin()->second.orders.front();
        }

        if (asks_.empty())
        {
            return nullptr;
        }

        return &asks_.begin()->second.orders.front();
    }

    const Order *OrderBook::best_order(OrderSide side) const
    {
        if (side != OrderSide::Buy &&
            side != OrderSide::Sell)
        {
            return nullptr;
        }

        if (side == OrderSide::Buy)
        {
            if (bids_.empty())
            {
                return nullptr;
            }

            return &bids_.begin()->second.orders.front();
        }

        if (asks_.empty())
        {
            return nullptr;
        }

        return &asks_.begin()->second.orders.front();
    }

    bool OrderBook::reduce_order_quantity(
        OrderId order_id,
        Quantity quantity)
    {
        auto index_it = order_index_.find(order_id);

        if (index_it == order_index_.end() || quantity == 0)
        {
            return false;
        }

        Order *order = &(*index_it->second.order_iterator);

        if (quantity > order->remaining_quantity)
        {
            return false;
        }

        const OrderLocation location = index_it->second;

        order->remaining_quantity -= quantity;

        if (location.side == OrderSide::Buy)
        {
            bids_.find(location.price)->second.total_quantity -= quantity;
        }
        else
        {
            asks_.find(location.price)->second.total_quantity -= quantity;
        }

        if (order->remaining_quantity == 0)
        {
            return remove_order(order_id);
        }

        order->status = OrderStatus::PartiallyFilled;

        return true;
    }

    OrderModificationResult OrderBook::modify_order(
        OrderId order_id,
        Price new_price,
        Quantity new_total_quantity,
        EventSequence new_priority_sequence)
    {
        auto index_it = order_index_.find(order_id);

        if (index_it == order_index_.end() || new_price <= 0 ||
            new_total_quantity == 0)
        {
            return OrderModificationResult::Rejected;
        }

        OrderLocation &location = index_it->second;
        Order &order = *location.order_iterator;

        const Quantity already_filled =
            order.original_quantity - order.remaining_quantity;

        if (new_total_quantity < already_filled)
        {
            return OrderModificationResult::Rejected;
        }

        // The requested total equals the already-filled quantity.
        // There is no remaining quantity, so remove the order.
        if (new_total_quantity == already_filled)
        {
            if (already_filled == 0)
                return OrderModificationResult::Rejected;

            return remove_order(order_id) ? OrderModificationResult::Removed : OrderModificationResult::Rejected;
        }

        const Quantity new_remaining_quantity = new_total_quantity - already_filled;

        const Quantity old_remaining_quantity = order.remaining_quantity;

        const Price old_price = location.price;
        const OrderSide side = location.side;

        const bool price_changed = new_price != old_price;
        const bool quantity_increased = new_remaining_quantity > old_remaining_quantity;

        const bool loses_priority = price_changed || quantity_increased;

        if (!price_changed)
        {
            if (side == OrderSide::Buy)
            {
                auto level_it = bids_.find(old_price);
                PriceLevel &level = level_it->second;

                if (new_remaining_quantity > old_remaining_quantity)
                {
                    const Quantity increase =
                        new_remaining_quantity - old_remaining_quantity;

                    if (increase >
                        std::numeric_limits<Quantity>::max() -
                            level.total_quantity)
                    {
                        return OrderModificationResult::Rejected;
                    }

                    level.total_quantity += increase;
                }
                else
                {
                    level.total_quantity -=
                        old_remaining_quantity - new_remaining_quantity;
                }

                if (loses_priority)
                {
                    level.orders.splice(
                        level.orders.end(),
                        level.orders,
                        location.order_iterator);
                }
            }
            else
            {
                auto level_it = asks_.find(old_price);
                PriceLevel &level = level_it->second;

                if (new_remaining_quantity > old_remaining_quantity)
                {
                    const Quantity increase =
                        new_remaining_quantity - old_remaining_quantity;

                    if (increase >
                        std::numeric_limits<Quantity>::max() -
                            level.total_quantity)
                    {
                        return OrderModificationResult::Rejected;
                    }

                    level.total_quantity += increase;
                }
                else
                {
                    level.total_quantity -=
                        old_remaining_quantity - new_remaining_quantity;
                }

                if (loses_priority)
                {
                    level.orders.splice(
                        level.orders.end(),
                        level.orders,
                        location.order_iterator);
                }
            }
        }
        else
        {
            // Create/find the destination level before modifying the
            // existing level, so allocation failure cannot lose the order.
            if (side == OrderSide::Buy)
            {
                auto [new_level_it, inserted] =
                    bids_.try_emplace(new_price);

                PriceLevel &new_level = new_level_it->second;

                if (new_remaining_quantity >
                    std::numeric_limits<Quantity>::max() -
                        new_level.total_quantity)
                {
                    if (inserted && new_level.orders.empty())
                    {
                        bids_.erase(new_level_it);
                    }

                    return OrderModificationResult::Rejected;
                }

                auto old_level_it = bids_.find(old_price);
                PriceLevel &old_level = old_level_it->second;

                new_level.orders.splice(
                    new_level.orders.end(),
                    old_level.orders,
                    location.order_iterator);

                old_level.total_quantity -= old_remaining_quantity;
                new_level.total_quantity += new_remaining_quantity;

                location.price = new_price;

                if (old_level.orders.empty())
                {
                    bids_.erase(old_level_it);
                }
            }
            else
            {
                auto [new_level_it, inserted] =
                    asks_.try_emplace(new_price);

                PriceLevel &new_level = new_level_it->second;

                if (new_remaining_quantity >
                    std::numeric_limits<Quantity>::max() -
                        new_level.total_quantity)
                {
                    if (inserted && new_level.orders.empty())
                    {
                        asks_.erase(new_level_it);
                    }

                    return OrderModificationResult::Rejected;
                }

                auto old_level_it = asks_.find(old_price);
                PriceLevel &old_level = old_level_it->second;

                new_level.orders.splice(
                    new_level.orders.end(),
                    old_level.orders,
                    location.order_iterator);

                old_level.total_quantity -= old_remaining_quantity;
                new_level.total_quantity += new_remaining_quantity;

                location.price = new_price;

                if (old_level.orders.empty())
                {
                    asks_.erase(old_level_it);
                }
            }
        }

        order.limit_price = new_price;
        order.original_quantity = new_total_quantity;
        order.remaining_quantity = new_remaining_quantity;

        order.status = already_filled > 0
                           ? OrderStatus::PartiallyFilled
                           : OrderStatus::Open;

        if (loses_priority)
        {
            order.priority_sequence = new_priority_sequence;
        }

        return OrderModificationResult::Modified;
    }

    std::optional<Price> OrderBook::best_bid_price() const
    {
        if (bids_.empty())
        {
            return std::nullopt;
        }

        return bids_.begin()->first;
    }

    std::optional<Price> OrderBook::best_ask_price() const
    {
        if (asks_.empty())
        {
            return std::nullopt;
        }

        return asks_.begin()->first;
    }

    bool OrderBook::empty() const
    {
        return order_index_.empty();
    }

    std::size_t OrderBook::size() const
    {
        return order_index_.size();
    }

}
