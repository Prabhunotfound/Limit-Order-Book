#include "matching_engine.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace exchange
{
    MatchingEngine::MatchingEngine(Instrument instrument) : instrument_(std::move(instrument))
    {
        if (instrument_.quantity_step == 0 || instrument_.minimum_order_quantity == 0 ||
            instrument_.symbol.empty())
            throw std::invalid_argument("Invalid instrument configuration");
    }

    bool MatchingEngine::validate_order(const Order &order, std::string &reason) const
    {
        if (order.id == 0)
            reason = "Invalid order ID";
        else if (order.instrument_id != instrument_.id)
            reason = "Instrument ID mismatch";
        else if (order.side != OrderSide::Buy && order.side != OrderSide::Sell)
            reason = "Invalid order side";
        else if (order.original_quantity == 0)
            reason = "Order quantity must be positive";
        else if (order.original_quantity < instrument_.minimum_order_quantity)
            reason = "Order quantity below minimum";
        else if (order.original_quantity % instrument_.quantity_step != 0)
            reason = "Order quantity violates instrument quantity step";
        else if (order.remaining_quantity != order.original_quantity)
            reason = "New order must have its full original quantity";
        else if (order.type == OrderType::Limit && (!order.limit_price.has_value() || *order.limit_price <= 0))
            reason = "Invalid limit price";
        else if (order.type == OrderType::Market && order.limit_price.has_value())
            reason = "Market order must not specify a limit price";
        else if (order.type != OrderType::Limit && order.type != OrderType::Market)
            reason = "Unsupported order type";
        else if (order.status != OrderStatus::Open)
            reason = "New order must have Open status";
        else
            return true;

        return false;
    }

    // Returns true when self-trade prevention cancels the incoming remainder.
    void MatchingEngine::match_order(Order &incoming_order, OrderProcessingResult &result)
    {
        Quantity cumulative_filled = incoming_order.original_quantity - incoming_order.remaining_quantity;
        const OrderSide opposite_side = incoming_order.side == OrderSide::Buy ? OrderSide::Sell : OrderSide::Buy;

        while (incoming_order.remaining_quantity > 0)
        {
            Order *resting_order = order_book_.best_order(opposite_side);
            if (resting_order == nullptr)
                break;

            const Price resting_price = *resting_order->limit_price;
            const bool crosses = incoming_order.type == OrderType::Market || (incoming_order.side == OrderSide::Buy
                                                                                  ? *incoming_order.limit_price >= resting_price
                                                                                  : *incoming_order.limit_price <= resting_price);

            if (!crosses)
                break;

            if (incoming_order.client_id == resting_order->client_id)
            {
                result.reports.push_back({incoming_order.id, incoming_order.client_id, incoming_order.client_request_id,
                                          OrderEventType::Cancelled, OrderStatus::Cancelled, 0, cumulative_filled,
                                          incoming_order.remaining_quantity, std::nullopt, std::nullopt,
                                          "Remaining quantity cancelled by self-trade prevention", next_event_sequence_++});
                incoming_order.remaining_quantity = 0;
                incoming_order.status = OrderStatus::Cancelled;
                return;
            }

            const OrderId resting_id = resting_order->id;
            const ClientId resting_client = resting_order->client_id;
            const ClientRequestId resting_request = resting_order->client_request_id;
            const Quantity executed = std::min(incoming_order.remaining_quantity, resting_order->remaining_quantity);
            const OrderId buy_id = incoming_order.side == OrderSide::Buy ? incoming_order.id : resting_id;
            const OrderId sell_id = incoming_order.side == OrderSide::Sell ? incoming_order.id : resting_id;
            const TradeId trade_id = next_trade_id_++;

            result.trades.push_back({trade_id, instrument_.id, buy_id, sell_id, resting_price, executed, next_event_sequence_++});

            incoming_order.remaining_quantity -= executed;
            cumulative_filled += executed;

            const Quantity resting_leaves = resting_order->remaining_quantity - executed;
            const Quantity resting_cumulative = resting_order->original_quantity - resting_leaves;
            const OrderStatus resting_status = resting_leaves == 0 ? OrderStatus::Filled : OrderStatus::PartiallyFilled;
            const OrderEventType resting_event = resting_leaves == 0 ? OrderEventType::Filled : OrderEventType::PartiallyFilled;

            if (!order_book_.reduce_order_quantity(resting_id, executed))
                throw std::logic_error("Order book inconsistency during matching");

            result.reports.push_back({resting_id, resting_client, resting_request, resting_event, resting_status,
                                      executed, resting_cumulative, resting_leaves, trade_id, resting_price, "",
                                      next_event_sequence_++});

            incoming_order.status = incoming_order.remaining_quantity == 0 ? OrderStatus::Filled : OrderStatus::PartiallyFilled;

            result.reports.push_back({incoming_order.id, incoming_order.client_id, incoming_order.client_request_id,
                                      incoming_order.remaining_quantity == 0 ? OrderEventType::Filled : OrderEventType::PartiallyFilled,
                                      incoming_order.status, executed, cumulative_filled, incoming_order.remaining_quantity,
                                      trade_id, resting_price, "", next_event_sequence_++});
        }
    }

    OrderProcessingResult MatchingEngine::submit_order(Order order)
    {
        OrderProcessingResult result;
        std::string reason;

        if (!validate_order(order, reason))
        {
            result.reports.push_back({order.id, order.client_id, order.client_request_id,
                                      OrderEventType::Rejected, std::nullopt, 0, 0, order.original_quantity,
                                      std::nullopt, std::nullopt, reason, next_event_sequence_++});
            return result;
        }

        if (!used_order_ids_.insert(order.id).second)
        {
            result.reports.push_back({order.id, order.client_id, order.client_request_id,
                                      OrderEventType::Rejected, std::nullopt, 0, 0, order.original_quantity,
                                      std::nullopt, std::nullopt, "Duplicate order ID", next_event_sequence_++});
            return result;
        }

        result.reports.push_back({order.id, order.client_id, order.client_request_id,
                                  OrderEventType::Accepted, OrderStatus::Open, 0, 0, order.remaining_quantity,
                                  std::nullopt, std::nullopt, "", next_event_sequence_++});

        match_order(order, result);

        if (order.remaining_quantity > 0)
        {
            if (order.type == OrderType::Limit)
            {
                order.status = order.original_quantity == order.remaining_quantity
                                   ? OrderStatus::Open
                                   : OrderStatus::PartiallyFilled;
                if (!order_book_.add_order(std::move(order)))
                    throw std::logic_error("Failed to add remaining limit order to book");
            }
            else
            {
                result.reports.push_back({order.id, order.client_id, order.client_request_id,
                                          OrderEventType::Cancelled, OrderStatus::Cancelled, 0,
                                          order.original_quantity - order.remaining_quantity, order.remaining_quantity,
                                          std::nullopt, std::nullopt, "Unfilled market order quantity cancelled",
                                          next_event_sequence_++});
            }
        }

        return result;
    }

    OrderProcessingResult MatchingEngine::cancel_order(OrderId order_id)
    {
        OrderProcessingResult result;
        const Order *active = order_book_.find_order(order_id);

        if (active == nullptr)
        {
            result.reports.push_back({order_id, 0, 0, OrderEventType::Rejected, std::nullopt,
                                      0, 0, 0, std::nullopt, std::nullopt,
                                      "Order not found or no longer active", next_event_sequence_++});
            return result;
        }

        const Order order = *active;
        if (!order_book_.remove_order(order_id))
            throw std::logic_error("Failed to remove active order");

        result.reports.push_back({order.id, order.client_id, order.client_request_id,
                                  OrderEventType::Cancelled, OrderStatus::Cancelled, 0,
                                  order.original_quantity - order.remaining_quantity, order.remaining_quantity,
                                  std::nullopt, std::nullopt, "", next_event_sequence_++});
        return result;
    }

    OrderProcessingResult MatchingEngine::modify_order(
        OrderId order_id, Price new_price, Quantity new_total_quantity)
    {
        OrderProcessingResult result;
        const Order *active = order_book_.find_order(order_id);

        if (active == nullptr)
        {
            result.reports.push_back({order_id, 0, 0, OrderEventType::Rejected, std::nullopt,
                                      0, 0, 0, std::nullopt, std::nullopt,
                                      "Order not found or no longer active", next_event_sequence_++});
            return result;
        }

        Order modified = *active;
        const Quantity filled = modified.original_quantity - modified.remaining_quantity;
        auto reject = [&](const std::string &reason)
        {
            result.reports.push_back({modified.id, modified.client_id, modified.client_request_id,
                                      OrderEventType::Rejected, std::nullopt, 0, filled, modified.remaining_quantity,
                                      std::nullopt, std::nullopt, reason, next_event_sequence_++});
        };

        if (new_price <= 0)
            reject("Invalid limit price");
        else if (new_total_quantity == 0)
            reject("Order quantity must be positive");
        else if (new_total_quantity < filled)
            reject("New total quantity cannot be below already-filled quantity");
        else if (new_total_quantity == filled)
        {
            if (!order_book_.remove_order(order_id))
                throw std::logic_error("Failed to remove order during modification");
            result.reports.push_back({modified.id, modified.client_id, modified.client_request_id,
                                      OrderEventType::Cancelled, OrderStatus::Cancelled, 0, filled,
                                      modified.remaining_quantity, std::nullopt, std::nullopt,
                                      "Remaining quantity cancelled by modification", next_event_sequence_++});
        }
        else if (new_total_quantity < instrument_.minimum_order_quantity)
            reject("Order quantity below minimum");
        else if (new_total_quantity % instrument_.quantity_step != 0)
            reject("Order quantity violates instrument quantity step");
        else if (order_book_.modify_order(order_id, new_price, new_total_quantity) ==
                 OrderModificationResult::Rejected)
            reject("Order book rejected the requested modification");
        else
        {
            modified = *order_book_.find_order(order_id);
            result.reports.push_back({modified.id, modified.client_id, modified.client_request_id,
                                      OrderEventType::Modified, modified.status, 0, filled, modified.remaining_quantity,
                                      std::nullopt, std::nullopt, "", next_event_sequence_++});

            const OrderSide opposite = modified.side == OrderSide::Buy ? OrderSide::Sell : OrderSide::Buy;
            const Order *best = order_book_.best_order(opposite);
            const bool marketable = best != nullptr && (modified.side == OrderSide::Buy ? new_price >= *best->limit_price : new_price <= *best->limit_price);

            if (marketable)
            {
                if (!order_book_.remove_order(order_id))
                    throw std::logic_error("Failed to remove marketable modified order");

                match_order(modified, result);
                if (modified.remaining_quantity > 0)
                {
                    modified.status = modified.original_quantity > modified.remaining_quantity
                                          ? OrderStatus::PartiallyFilled
                                          : OrderStatus::Open;
                    if (!order_book_.add_order(std::move(modified)))
                        throw std::logic_error("Failed to rest remaining modified order");
                }
            }
        }

        return result;
    }

    const OrderBook &MatchingEngine::order_book() const
    {
        return order_book_;
    }

    const Instrument &MatchingEngine::instrument() const
    {
        return instrument_;
    }
}
