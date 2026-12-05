#include "matching_engine.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace exchange
{
    MatchingEngine::MatchingEngine(Instrument instrument) : instrument_(std::move(instrument))
    {
        if (instrument_.quantity_step == 0 || instrument_.minimum_order_quantity == 0 || instrument_.symbol.empty())
            throw std::invalid_argument("Invalid instrument configuration");
    }

    void MatchingEngine::set_event_handler(std::function<void(const ExchangeEvent &)> handler)
    {
        event_handler_ = std::move(handler);
    }

    void MatchingEngine::dispatch_event(const ExchangeEvent &event) const
    {
        if (!event_handler_)
            return;

        try
        {
            event_handler_(event);
        }
        catch (const std::exception &error)
        {
            std::cerr << "Exchange event handler failed: " << error.what() << '\n';
        }
        catch (...)
        {
            std::cerr << "Exchange event handler failed with an unknown error\n";
        }
    }

    void MatchingEngine::record_order_event(OrderProcessingResult &result, const Order &order, ExecutionReport report, bool has_order_context)
    {
        result.reports.push_back(report);
        dispatch_event(OrderLogEvent{order, std::move(report), has_order_context});
    }

    void MatchingEngine::record_trade_event(OrderProcessingResult &result, const Trade &trade, ClientId buy_client_id, ClientId sell_client_id)
    {
        result.trades.push_back(trade);
        dispatch_event(TradeLogEvent{trade, buy_client_id, sell_client_id});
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

    void MatchingEngine::match_order(Order &incoming_order, OrderProcessingResult &result)
    {
        Quantity cumulative_filled = incoming_order.original_quantity - incoming_order.remaining_quantity;
        const OrderSide opposite_side = (incoming_order.side == OrderSide::Buy) ? OrderSide::Sell : OrderSide::Buy;

        while (incoming_order.remaining_quantity > 0)
        {
            Order *resting_order = order_book_.best_order(opposite_side);
            if (resting_order == nullptr)
                break;

            const Price resting_price = *resting_order->limit_price;
            const bool crosses = (incoming_order.type == OrderType::Market) || (incoming_order.side == OrderSide::Buy ? *incoming_order.limit_price >= resting_price : *incoming_order.limit_price <= resting_price);
            if (!crosses)
                break;

            if (incoming_order.client_id == resting_order->client_id)
            {
                incoming_order.remaining_quantity = 0;
                incoming_order.status = OrderStatus::Cancelled;
                record_order_event(result, incoming_order,
                                   {incoming_order.id, incoming_order.client_id, incoming_order.client_request_id,
                                    OrderEventType::Cancelled, OrderStatus::Cancelled, 0, cumulative_filled,
                                    incoming_order.original_quantity - cumulative_filled, std::nullopt, std::nullopt,
                                    "Remaining quantity cancelled by self-trade prevention", next_event_sequence_++});
                return;
            }

            const Order resting_snapshot = *resting_order;
            const OrderId resting_id = resting_order->id;
            const ClientId resting_client = resting_order->client_id;
            const ClientRequestId resting_request = resting_order->client_request_id;
            const Quantity executed = std::min(incoming_order.remaining_quantity, resting_order->remaining_quantity);
            const OrderId buy_id = (incoming_order.side == OrderSide::Buy) ? incoming_order.id : resting_id;
            const OrderId sell_id = (incoming_order.side == OrderSide::Sell) ? incoming_order.id : resting_id;
            const ClientId buy_client = (incoming_order.side == OrderSide::Buy) ? incoming_order.client_id : resting_client;
            const ClientId sell_client = (incoming_order.side == OrderSide::Sell) ? incoming_order.client_id : resting_client;
            const Trade trade{next_trade_id_++, instrument_.id, buy_id, sell_id, resting_price, executed, next_event_sequence_++};
            record_trade_event(result, trade, buy_client, sell_client);

            incoming_order.remaining_quantity -= executed;
            cumulative_filled += executed;
            incoming_order.status = (incoming_order.remaining_quantity == 0) ? OrderStatus::Filled
                                                                             : OrderStatus::PartiallyFilled;

            const Quantity resting_leaves = resting_snapshot.remaining_quantity - executed;
            const Quantity resting_cumulative = resting_snapshot.original_quantity - resting_leaves;
            const OrderStatus resting_status = (resting_leaves == 0) ? OrderStatus::Filled : OrderStatus::PartiallyFilled;
            const OrderEventType resting_event = (resting_leaves == 0) ? OrderEventType::Filled : OrderEventType::PartiallyFilled;

            if (!order_book_.reduce_order_quantity(resting_id, executed))
                throw std::logic_error("Order book inconsistency during matching");

            Order resting_event_order = resting_snapshot;
            resting_event_order.remaining_quantity = resting_leaves;
            resting_event_order.status = resting_status;
            record_order_event(result, resting_event_order,
                               {resting_id, resting_client, resting_request, resting_event, resting_status,
                                executed, resting_cumulative, resting_leaves, trade.id, resting_price, "",
                                next_event_sequence_++});

            record_order_event(result, incoming_order,
                               {incoming_order.id, incoming_order.client_id, incoming_order.client_request_id,
                                (incoming_order.remaining_quantity == 0) ? OrderEventType::Filled : OrderEventType::PartiallyFilled,
                                incoming_order.status, executed, cumulative_filled, incoming_order.remaining_quantity,
                                trade.id, resting_price, "", next_event_sequence_++});
        }
    }

    OrderProcessingResult MatchingEngine::submit_order(Order order)
    {
        OrderProcessingResult result;
        std::string reason;

        if (!validate_order(order, reason))
        {
            record_order_event(result, order,
                               {order.id, order.client_id, order.client_request_id, OrderEventType::Rejected,
                                std::nullopt, 0, 0, order.original_quantity, std::nullopt, std::nullopt,
                                reason, next_event_sequence_++});
            return result;
        }

        if (!used_order_ids_.insert(order.id).second)
        {
            record_order_event(result, order,
                               {order.id, order.client_id, order.client_request_id, OrderEventType::Rejected,
                                std::nullopt, 0, 0, order.original_quantity, std::nullopt, std::nullopt,
                                "Duplicate order ID", next_event_sequence_++});
            return result;
        }

        record_order_event(result, order,
                           {order.id, order.client_id, order.client_request_id, OrderEventType::Accepted,
                            OrderStatus::Open, 0, 0, order.remaining_quantity, std::nullopt, std::nullopt,
                            "", next_event_sequence_++});

        match_order(order, result);

        if (order.remaining_quantity > 0)
        {
            if (order.type == OrderType::Limit)
            {
                order.status = (order.original_quantity == order.remaining_quantity) ? OrderStatus::Open : OrderStatus::PartiallyFilled;
                if (!order_book_.add_order(std::move(order)))
                    throw std::logic_error("Failed to add remaining limit order to book");
            }
            else
            {
                order.status = OrderStatus::Cancelled;
                record_order_event(result, order,
                                   {order.id, order.client_id, order.client_request_id, OrderEventType::Cancelled,
                                    OrderStatus::Cancelled, 0, order.original_quantity - order.remaining_quantity,
                                    order.remaining_quantity, std::nullopt, std::nullopt,
                                    "Unfilled market order quantity cancelled", next_event_sequence_++});
            }
        }

        return result;
    }

    OrderProcessingResult MatchingEngine::cancel_order(
        OrderId order_id,
        ClientId client_id,
        ClientRequestId client_request_id)
    {
        OrderProcessingResult result;
        const Order *active = order_book_.find_order(order_id);

        auto reject = [&](const std::string &reason)
        {
            Order unknown{};
            unknown.id = order_id;

            record_order_event(
                result,
                unknown,
                {order_id, client_id, client_request_id, OrderEventType::Rejected,
                 std::nullopt, 0, 0, 0, std::nullopt, std::nullopt,
                 reason, next_event_sequence_++},
                false);
        };

        if (active == nullptr)
        {
            reject("Order not found or no longer active");
            return result;
        }

        if (active->client_id != client_id)
        {
            reject("Order does not belong to requesting client");
            return result;
        }

        Order order = *active;

        if (!order_book_.remove_order(order_id))
            throw std::logic_error("Failed to remove active order");

        order.status = OrderStatus::Cancelled;

        record_order_event(
            result,
            order,
            {order.id, client_id, client_request_id, OrderEventType::Cancelled,
             OrderStatus::Cancelled, 0,
             order.original_quantity - order.remaining_quantity,
             order.remaining_quantity, std::nullopt, std::nullopt,
             "", next_event_sequence_++});

        return result;
    }

    OrderProcessingResult MatchingEngine::modify_order(
        OrderId order_id,
        ClientId client_id,
        ClientRequestId client_request_id,
        Price new_price,
        Quantity new_total_quantity)
    {
        OrderProcessingResult result;
        const Order *active = order_book_.find_order(order_id);

        auto reject = [&](const std::string &reason)
        {
            Order unknown{};
            unknown.id = order_id;

            record_order_event(
                result,
                unknown,
                {order_id, client_id, client_request_id, OrderEventType::Rejected,
                 std::nullopt, 0, 0, 0, std::nullopt, std::nullopt,
                 reason, next_event_sequence_++},
                false);
        };

        if (active == nullptr)
        {
            reject("Order not found or no longer active");
            return result;
        }

        if (active->client_id != client_id)
        {
            reject("Order does not belong to requesting client");
            return result;
        }

        Order modified = *active;
        const Quantity filled = modified.original_quantity - modified.remaining_quantity;

        auto reject_modification = [&](const std::string &reason)
        {
            record_order_event(
                result,
                modified,
                {modified.id, client_id, client_request_id,
                 OrderEventType::Rejected, std::nullopt, 0, filled,
                 modified.remaining_quantity, std::nullopt, std::nullopt,
                 reason, next_event_sequence_++});
        };

        if (new_price <= 0)
            reject_modification("Invalid limit price");
        else if (new_total_quantity == 0)
            reject_modification("Order quantity must be positive");
        else if (new_total_quantity < filled)
            reject_modification("New total quantity cannot be below already-filled quantity");
        else if (new_total_quantity == filled)
        {
            if (!order_book_.remove_order(order_id))
                throw std::logic_error("Failed to remove order during modification");

            modified.status = OrderStatus::Cancelled;

            record_order_event(
                result,
                modified,
                {modified.id, client_id, client_request_id,
                 OrderEventType::Cancelled, OrderStatus::Cancelled, 0,
                 filled, modified.remaining_quantity, std::nullopt, std::nullopt,
                 "Remaining quantity cancelled by modification",
                 next_event_sequence_++});
        }
        else if (new_total_quantity < instrument_.minimum_order_quantity)
            reject_modification("Order quantity below minimum");
        else if (new_total_quantity % instrument_.quantity_step != 0)
            reject_modification("Order quantity violates instrument quantity step");
        else if (order_book_.modify_order(order_id, new_price, new_total_quantity) ==
                 OrderModificationResult::Rejected)
            reject_modification("Order book rejected the requested modification");
        else
        {
            Order *updated = order_book_.find_order(order_id);

            if (updated == nullptr)
                throw std::logic_error("Modified order not found in order book");

            updated->client_request_id = client_request_id;
            modified = *updated;

            record_order_event(
                result,
                modified,
                {modified.id, client_id, client_request_id,
                 OrderEventType::Modified, modified.status, 0,
                 filled, modified.remaining_quantity, std::nullopt, std::nullopt,
                 "", next_event_sequence_++});

            const OrderSide opposite =
                (modified.side == OrderSide::Buy) ? OrderSide::Sell : OrderSide::Buy;

            const Order *best = order_book_.best_order(opposite);

            const bool marketable =
                (best != nullptr) &&
                ((modified.side == OrderSide::Buy)
                     ? new_price >= *best->limit_price
                     : new_price <= *best->limit_price);

            if (marketable)
            {
                if (!order_book_.remove_order(order_id))
                    throw std::logic_error("Failed to remove marketable modified order");

                match_order(modified, result);

                if (modified.remaining_quantity > 0)
                {
                    modified.status =
                        (modified.original_quantity > modified.remaining_quantity)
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
