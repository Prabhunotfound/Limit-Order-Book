
#include "matching_engine.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace exchange
{

    MatchingEngine::MatchingEngine(Instrument instrument)
        : instrument_(std::move(instrument))
    {
        if (instrument_.quantity_step == 0 ||
            instrument_.minimum_order_quantity == 0 ||
            instrument_.symbol.empty())
        {
            throw std::invalid_argument("Invalid instrument configuration");
        }
    }

    bool MatchingEngine::validate_order(
        const Order &order,
        std::string &reason) const
    {
        if (order.id == 0)
        {
            reason = "Invalid order ID";
            return false;
        }

        if (order.instrument_id != instrument_.id)
        {
            reason = "Instrument ID mismatch";
            return false;
        }

        if (order.side != OrderSide::Buy &&
            order.side != OrderSide::Sell)
        {
            reason = "Invalid order side";
            return false;
        }

        if (order.original_quantity == 0)
        {
            reason = "Order quantity must be positive";
            return false;
        }

        if (order.original_quantity < instrument_.minimum_order_quantity)
        {
            reason = "Order quantity below minimum";
            return false;
        }

        if (order.original_quantity % instrument_.quantity_step != 0)
        {
            reason = "Order quantity violates instrument quantity step";
            return false;
        }

        if (order.remaining_quantity != order.original_quantity)
        {
            reason = "New order must have its full original quantity";
            return false;
        }

        if (order.type == OrderType::Limit)
        {
            if (!order.limit_price.has_value() || *order.limit_price <= 0)
            {
                reason = "Invalid limit price";
                return false;
            }
        }
        else if (order.type == OrderType::Market)
        {
            if (order.limit_price.has_value())
            {
                reason = "Market order must not specify a limit price";
                return false;
            }
        }
        else
        {
            reason = "Unsupported order type";
            return false;
        }

        if (order.status != OrderStatus::Open)
        {
            reason = "New order must have Open status";
            return false;
        }

        return true;
    }

    OrderProcessingResult MatchingEngine::submit_order(Order order)
    {
        OrderProcessingResult result;

        std::string rejection_reason;

        if (!validate_order(order, rejection_reason))
        {
            result.reports.push_back({order.id,
                                      order.client_id,
                                      order.client_request_id,
                                      OrderEventType::Rejected,
                                      std::nullopt,
                                      0,
                                      0,
                                      order.original_quantity,
                                      std::nullopt,
                                      std::nullopt,
                                      rejection_reason,
                                      next_event_sequence_++});

            return result;
        }

        // An order ID cannot be reused, even if the previous order
        // has already been completely filled or cancelled.
        const auto [id_iterator, id_inserted] =
            used_order_ids_.insert(order.id);

        (void)id_iterator;

        if (!id_inserted)
        {
            result.reports.push_back({order.id,
                                      order.client_id,
                                      order.client_request_id,
                                      OrderEventType::Rejected,
                                      std::nullopt,
                                      0,
                                      0,
                                      order.original_quantity,
                                      std::nullopt,
                                      std::nullopt,
                                      "Duplicate order ID",
                                      next_event_sequence_++});

            return result;
        }

        result.accepted = true;

        order.priority_sequence = next_priority_sequence_++;
        order.status = OrderStatus::Open;

        const OrderId incoming_order_id = order.id;
        const ClientId incoming_client_id = order.client_id;
        const ClientRequestId incoming_request_id = order.client_request_id;

        Quantity remaining_quantity = order.remaining_quantity;
        Quantity cumulative_filled_quantity = 0;

        result.reports.push_back({incoming_order_id,
                                  incoming_client_id,
                                  incoming_request_id,
                                  OrderEventType::Accepted,
                                  OrderStatus::Open,
                                  0,
                                  0,
                                  remaining_quantity,
                                  std::nullopt,
                                  std::nullopt,
                                  "",
                                  next_event_sequence_++});

        while (remaining_quantity > 0)
        {
            const OrderSide opposite_side =
                order.side == OrderSide::Buy
                    ? OrderSide::Sell
                    : OrderSide::Buy;

            Order *resting_order = order_book_.best_order(opposite_side);

            if (resting_order == nullptr)
            {
                break;
            }

            const Price resting_price = *resting_order->limit_price;

            bool prices_cross = false;

            if (order.type == OrderType::Market)
            {
                prices_cross = true;
            }
            else if (order.side == OrderSide::Buy)
            {
                prices_cross = *order.limit_price >= resting_price;
            }
            else
            {
                prices_cross = *order.limit_price <= resting_price;
            }

            if (!prices_cross)
            {
                break;
            }

            const OrderId resting_order_id = resting_order->id;
            const ClientId resting_client_id = resting_order->client_id;
            const ClientRequestId resting_request_id =
                resting_order->client_request_id;

            const Quantity resting_remaining =
                resting_order->remaining_quantity;

            const Quantity executed_quantity =
                std::min(remaining_quantity, resting_remaining);

            const OrderId buy_order_id =
                order.side == OrderSide::Buy
                    ? incoming_order_id
                    : resting_order_id;

            const OrderId sell_order_id =
                order.side == OrderSide::Sell
                    ? incoming_order_id
                    : resting_order_id;

            const TradeId trade_id = next_trade_id_++;

            const EventSequence trade_event_sequence =
                next_event_sequence_++;

            result.trades.push_back({trade_id,
                                     instrument_.id,
                                     buy_order_id,
                                     sell_order_id,
                                     resting_price,
                                     executed_quantity,
                                     trade_event_sequence});

            remaining_quantity -= executed_quantity;
            cumulative_filled_quantity += executed_quantity;

            const Quantity resting_new_quantity =
                resting_remaining - executed_quantity;

            const OrderStatus resting_status =
                resting_new_quantity == 0
                    ? OrderStatus::Filled
                    : OrderStatus::PartiallyFilled;

            const OrderEventType resting_event =
                resting_new_quantity == 0
                    ? OrderEventType::Filled
                    : OrderEventType::PartiallyFilled;

            const Quantity resting_cumulative_filled =
                resting_order->original_quantity - resting_new_quantity;

            if (!order_book_.reduce_order_quantity(
                    resting_order_id,
                    executed_quantity))
            {
                throw std::logic_error(
                    "Order book inconsistency during matching");
            }

            result.reports.push_back({resting_order_id,
                                      resting_client_id,
                                      resting_request_id,
                                      resting_event,
                                      resting_status,
                                      executed_quantity,
                                      resting_cumulative_filled,
                                      resting_new_quantity,
                                      trade_id,
                                      resting_price,
                                      "",
                                      next_event_sequence_++});

            const OrderStatus incoming_status =
                remaining_quantity == 0
                    ? OrderStatus::Filled
                    : OrderStatus::PartiallyFilled;

            const OrderEventType incoming_event =
                remaining_quantity == 0
                    ? OrderEventType::Filled
                    : OrderEventType::PartiallyFilled;

            result.reports.push_back({incoming_order_id,
                                      incoming_client_id,
                                      incoming_request_id,
                                      incoming_event,
                                      incoming_status,
                                      executed_quantity,
                                      cumulative_filled_quantity,
                                      remaining_quantity,
                                      trade_id,
                                      resting_price,
                                      "",
                                      next_event_sequence_++});
        }

        if (remaining_quantity > 0)
        {
            if (order.type == OrderType::Limit)
            {
                order.remaining_quantity = remaining_quantity;

                order.status =
                    cumulative_filled_quantity > 0
                        ? OrderStatus::PartiallyFilled
                        : OrderStatus::Open;

                if (!order_book_.add_order(std::move(order)))
                {
                    throw std::logic_error(
                        "Failed to add remaining limit order to book");
                }
            }
            else
            {
                result.reports.push_back({incoming_order_id,
                                          incoming_client_id,
                                          incoming_request_id,
                                          OrderEventType::Cancelled,
                                          OrderStatus::Cancelled,
                                          0,
                                          cumulative_filled_quantity,
                                          remaining_quantity,
                                          std::nullopt,
                                          std::nullopt,
                                          "Unfilled market order quantity cancelled",
                                          next_event_sequence_++});
            }
        }

        return result;
    }

    OrderProcessingResult MatchingEngine::cancel_order(OrderId order_id)
    {
        OrderProcessingResult result;

        const Order *active_order = order_book_.find_order(order_id);

        if (active_order == nullptr)
        {
            result.reports.push_back({order_id,
                                      0,
                                      0,
                                      OrderEventType::Rejected,
                                      std::nullopt,
                                      0,
                                      0,
                                      0,
                                      std::nullopt,
                                      std::nullopt,
                                      "Order not found or no longer active",
                                      next_event_sequence_++});

            return result;
        }

        // Copy the order details before removing it from the book.
        const Order order = *active_order;

        const Quantity cumulative_filled_quantity =
            order.original_quantity - order.remaining_quantity;

        const Quantity cancelled_quantity = order.remaining_quantity;

        if (!order_book_.remove_order(order_id))
        {
            result.reports.push_back({order.id,
                                      order.client_id,
                                      order.client_request_id,
                                      OrderEventType::Rejected,
                                      std::nullopt,
                                      0,
                                      cumulative_filled_quantity,
                                      cancelled_quantity,
                                      std::nullopt,
                                      std::nullopt,
                                      "Failed to remove order from order book",
                                      next_event_sequence_++});

            return result;
        }

        result.accepted = true;

        result.reports.push_back({order.id,
                                  order.client_id,
                                  order.client_request_id,
                                  OrderEventType::Cancelled,
                                  OrderStatus::Cancelled,
                                  0,
                                  cumulative_filled_quantity,
                                  cancelled_quantity,
                                  std::nullopt,
                                  std::nullopt,
                                  "",
                                  next_event_sequence_++});

        return result;
    }

    OrderProcessingResult MatchingEngine::modify_order(
        OrderId order_id,
        Price new_price,
        Quantity new_total_quantity)
    {
        OrderProcessingResult result;

        const Order *active_order = order_book_.find_order(order_id);

        if (active_order == nullptr)
        {
            result.reports.push_back({order_id,
                                      0,
                                      0,
                                      OrderEventType::Rejected,
                                      std::nullopt,
                                      0,
                                      0,
                                      0,
                                      std::nullopt,
                                      std::nullopt,
                                      "Order not found or no longer active",
                                      next_event_sequence_++});

            return result;
        }

        // Keep a copy because the order may be removed from the book
        // before it is matched as an incoming order.
        Order modified_order = *active_order;

        const Quantity already_filled =
            modified_order.original_quantity -
            modified_order.remaining_quantity;

        auto reject_modification =
            [&](const std::string &reason)
        {
            result.reports.push_back({modified_order.id,
                                      modified_order.client_id,
                                      modified_order.client_request_id,
                                      OrderEventType::Rejected,
                                      std::nullopt,
                                      0,
                                      already_filled,
                                      modified_order.remaining_quantity,
                                      std::nullopt,
                                      std::nullopt,
                                      reason,
                                      next_event_sequence_++});

            return result;
        };

        if (new_price <= 0)
        {
            return reject_modification("Invalid limit price");
        }

        if (new_total_quantity == 0)
        {
            return reject_modification("Order quantity must be positive");
        }

        if (new_total_quantity < already_filled)
        {
            return reject_modification(
                "New total quantity cannot be below already-filled quantity");
        }

        // Setting the new total equal to the already-filled quantity
        // removes the remaining quantity. Treat it as cancellation.
        if (new_total_quantity == already_filled)
        {
            if (!order_book_.remove_order(order_id))
            {
                return reject_modification(
                    "Failed to remove order during modification");
            }

            result.accepted = true;

            result.reports.push_back({modified_order.id,
                                      modified_order.client_id,
                                      modified_order.client_request_id,
                                      OrderEventType::Cancelled,
                                      OrderStatus::Cancelled,
                                      0,
                                      already_filled,
                                      modified_order.remaining_quantity,
                                      std::nullopt,
                                      std::nullopt,
                                      "Remaining quantity cancelled by modification",
                                      next_event_sequence_++});

            return result;
        }

        if (new_total_quantity < instrument_.minimum_order_quantity)
        {
            return reject_modification("Order quantity below minimum");
        }

        if (new_total_quantity % instrument_.quantity_step != 0)
        {
            return reject_modification(
                "Order quantity violates instrument quantity step");
        }

        const Quantity new_remaining_quantity =
            new_total_quantity - already_filled;

        const bool loses_priority =
            new_price != *modified_order.limit_price ||
            new_remaining_quantity > modified_order.remaining_quantity;

        const EventSequence new_priority_sequence =
            loses_priority
                ? next_priority_sequence_++
                : modified_order.priority_sequence;

        const OrderModificationResult modification_result =
            order_book_.modify_order(
                order_id,
                new_price,
                new_total_quantity,
                new_priority_sequence);

        if (modification_result == OrderModificationResult::Rejected)
        {
            return reject_modification(
                "Order book rejected the requested modification");
        }

        if (modification_result == OrderModificationResult::Removed)
        {
            // This case is handled above. Keep this guard in case the
            // OrderBook implementation changes independently.
            result.accepted = true;

            result.reports.push_back({modified_order.id,
                                      modified_order.client_id,
                                      modified_order.client_request_id,
                                      OrderEventType::Cancelled,
                                      OrderStatus::Cancelled,
                                      0,
                                      already_filled,
                                      modified_order.remaining_quantity,
                                      std::nullopt,
                                      std::nullopt,
                                      "Remaining quantity cancelled by modification",
                                      next_event_sequence_++});

            return result;
        }

        const Order *updated_order = order_book_.find_order(order_id);

        if (updated_order == nullptr)
        {
            throw std::logic_error(
                "Modified order missing from order book");
        }

        modified_order = *updated_order;

        result.accepted = true;

        result.reports.push_back({modified_order.id,
                                  modified_order.client_id,
                                  modified_order.client_request_id,
                                  OrderEventType::Modified,
                                  modified_order.status,
                                  0,
                                  already_filled,
                                  modified_order.remaining_quantity,
                                  std::nullopt,
                                  std::nullopt,
                                  "",
                                  next_event_sequence_++});

        // Check whether the modified limit price now crosses the
        // opposite side of the book.
        const OrderSide opposite_side =
            modified_order.side == OrderSide::Buy
                ? OrderSide::Sell
                : OrderSide::Buy;

        const Order *best_opposite_order =
            order_book_.best_order(opposite_side);

        bool prices_cross = false;

        if (best_opposite_order != nullptr)
        {
            const Price best_opposite_price =
                *best_opposite_order->limit_price;

            if (modified_order.side == OrderSide::Buy)
            {
                prices_cross = new_price >= best_opposite_price;
            }
            else
            {
                prices_cross = new_price <= best_opposite_price;
            }
        }

        // If the modified order is not marketable, it remains in its
        // current queue. This is important for preserving FIFO priority
        // after a same-price quantity reduction.
        if (!prices_cross)
        {
            return result;
        }

        if (!order_book_.remove_order(order_id))
        {
            throw std::logic_error(
                "Failed to remove marketable modified order");
        }

        Quantity remaining_quantity =
            modified_order.remaining_quantity;

        Quantity cumulative_filled_quantity =
            already_filled;

        const OrderId incoming_order_id = modified_order.id;
        const ClientId incoming_client_id = modified_order.client_id;
        const ClientRequestId incoming_request_id =
            modified_order.client_request_id;

        while (remaining_quantity > 0)
        {
            Order *resting_order =
                order_book_.best_order(opposite_side);

            if (resting_order == nullptr)
            {
                break;
            }

            const Price resting_price =
                *resting_order->limit_price;

            const bool still_crosses =
                modified_order.side == OrderSide::Buy
                    ? new_price >= resting_price
                    : new_price <= resting_price;

            if (!still_crosses)
            {
                break;
            }

            const OrderId resting_order_id = resting_order->id;
            const ClientId resting_client_id = resting_order->client_id;
            const ClientRequestId resting_request_id =
                resting_order->client_request_id;

            const Quantity resting_remaining =
                resting_order->remaining_quantity;

            const Quantity executed_quantity =
                std::min(remaining_quantity, resting_remaining);

            const OrderId buy_order_id =
                modified_order.side == OrderSide::Buy
                    ? incoming_order_id
                    : resting_order_id;

            const OrderId sell_order_id =
                modified_order.side == OrderSide::Sell
                    ? incoming_order_id
                    : resting_order_id;

            const TradeId trade_id = next_trade_id_++;

            const EventSequence trade_event_sequence =
                next_event_sequence_++;

            result.trades.push_back({trade_id,
                                     instrument_.id,
                                     buy_order_id,
                                     sell_order_id,
                                     resting_price,
                                     executed_quantity,
                                     trade_event_sequence});

            remaining_quantity -= executed_quantity;
            cumulative_filled_quantity += executed_quantity;

            const Quantity resting_new_quantity =
                resting_remaining - executed_quantity;

            const OrderStatus resting_status =
                resting_new_quantity == 0
                    ? OrderStatus::Filled
                    : OrderStatus::PartiallyFilled;

            const OrderEventType resting_event =
                resting_new_quantity == 0
                    ? OrderEventType::Filled
                    : OrderEventType::PartiallyFilled;

            const Quantity resting_cumulative_filled =
                resting_order->original_quantity - resting_new_quantity;

            if (!order_book_.reduce_order_quantity(
                    resting_order_id,
                    executed_quantity))
            {
                throw std::logic_error(
                    "Order book inconsistency during modified-order matching");
            }

            result.reports.push_back({resting_order_id,
                                      resting_client_id,
                                      resting_request_id,
                                      resting_event,
                                      resting_status,
                                      executed_quantity,
                                      resting_cumulative_filled,
                                      resting_new_quantity,
                                      trade_id,
                                      resting_price,
                                      "",
                                      next_event_sequence_++});

            const OrderStatus incoming_status =
                remaining_quantity == 0
                    ? OrderStatus::Filled
                    : OrderStatus::PartiallyFilled;

            const OrderEventType incoming_event =
                remaining_quantity == 0
                    ? OrderEventType::Filled
                    : OrderEventType::PartiallyFilled;

            result.reports.push_back({incoming_order_id,
                                      incoming_client_id,
                                      incoming_request_id,
                                      incoming_event,
                                      incoming_status,
                                      executed_quantity,
                                      cumulative_filled_quantity,
                                      remaining_quantity,
                                      trade_id,
                                      resting_price,
                                      "",
                                      next_event_sequence_++});
        }

        if (remaining_quantity > 0)
        {
            modified_order.remaining_quantity = remaining_quantity;
            modified_order.status =
                cumulative_filled_quantity > 0
                    ? OrderStatus::PartiallyFilled
                    : OrderStatus::Open;

            if (!order_book_.add_order(std::move(modified_order)))
            {
                throw std::logic_error(
                    "Failed to rest remaining modified order");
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
