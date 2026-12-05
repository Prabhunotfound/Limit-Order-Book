#include "matching_engine.h"

#include <cassert>
#include <iostream>

using namespace exchange;

namespace
{
    bool was_accepted(const OrderProcessingResult &result)
    {
        return !result.reports.empty() &&
               result.reports.front().event_type != OrderEventType::Rejected;
    }

    Instrument make_instrument()
    {
        return Instrument{
            1,      // id
            "TEST", // symbol
            1,      // quantity step
            1       // minimum order quantity
        };
    }

    Order make_order(
        OrderId id,
        OrderSide side,
        OrderType type,
        Price price,
        Quantity quantity,
        ClientId client_id = 0)
    {
        return Order{
            id,
            client_id == 0 ? id : client_id, // client_id
            id, // client_request_id
            1,  // instrument_id
            side,
            type,
            type == OrderType::Limit
                ? std::optional<Price>{price}
                : std::nullopt,
            quantity,
            quantity,
            OrderStatus::Open};
    }

    void test_limit_order_rests()
    {
        MatchingEngine engine(make_instrument());

        auto result = engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 100, 10));

        assert(was_accepted(result));
        assert(result.trades.empty());
        assert(engine.order_book().size() == 1);

        const Order *resting = engine.order_book().find_order(1);

        assert(resting != nullptr);
        assert(resting->remaining_quantity == 10);
        assert(resting->status == OrderStatus::Open);

        std::cout << "[PASS] Limit order rests\n";
    }

    void test_exact_price_match()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 100, 10));

        auto result = engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 100, 10));

        assert(was_accepted(result));
        assert(result.trades.size() == 1);

        const Trade &trade = result.trades[0];

        assert(trade.buy_order_id == 2);
        assert(trade.sell_order_id == 1);
        assert(trade.execution_price == 100);
        assert(trade.executed_quantity == 10);

        assert(engine.order_book().empty());

        std::cout << "[PASS] Exact price match\n";
    }

    void test_partial_fill()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 100, 5));

        auto result = engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 100, 10));

        assert(was_accepted(result));
        assert(result.trades.size() == 1);
        assert(result.trades[0].executed_quantity == 5);

        const Order *resting = engine.order_book().find_order(2);

        assert(resting != nullptr);
        assert(resting->remaining_quantity == 5);
        assert(resting->status == OrderStatus::PartiallyFilled);

        std::cout << "[PASS] Partial fill\n";
    }

    void test_price_priority()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 102, 5));

        engine.submit_order(
            make_order(2, OrderSide::Sell, OrderType::Limit, 100, 5));

        auto result = engine.submit_order(
            make_order(3, OrderSide::Buy, OrderType::Limit, 105, 5));

        assert(result.trades.size() == 1);
        assert(result.trades[0].sell_order_id == 2);
        assert(result.trades[0].execution_price == 100);

        std::cout << "[PASS] Price priority\n";
    }

    void test_fifo_priority()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 100, 5));

        engine.submit_order(
            make_order(2, OrderSide::Sell, OrderType::Limit, 100, 5));

        auto result = engine.submit_order(
            make_order(3, OrderSide::Buy, OrderType::Limit, 100, 7));

        assert(result.trades.size() == 2);

        assert(result.trades[0].sell_order_id == 1);
        assert(result.trades[0].executed_quantity == 5);

        assert(result.trades[1].sell_order_id == 2);
        assert(result.trades[1].executed_quantity == 2);

        const Order *remaining = engine.order_book().find_order(2);

        assert(remaining != nullptr);
        assert(remaining->remaining_quantity == 3);

        std::cout << "[PASS] FIFO priority\n";
    }

    void test_market_order_remainder()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 100, 4));

        auto result = engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Market, 0, 10));

        assert(was_accepted(result));
        assert(result.trades.size() == 1);
        assert(result.trades[0].executed_quantity == 4);

        assert(engine.order_book().size() == 0);

        bool cancellation_found = false;

        for (const auto &report : result.reports)
        {
            if (report.event_type == OrderEventType::Cancelled)
            {
                cancellation_found = true;
                assert(report.leaves_quantity == 6);
            }
        }

        assert(cancellation_found);

        std::cout << "[PASS] Market order remainder cancellation\n";
    }

    void test_non_crossing_limit_order()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 100, 10));

        auto result = engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 99, 10));

        assert(was_accepted(result));
        assert(result.trades.empty());
        assert(engine.order_book().size() == 2);

        assert(engine.order_book().best_bid_price() == 99);
        assert(engine.order_book().best_ask_price() == 100);

        std::cout << "[PASS] Non-crossing limit order\n";
    }

    void test_wrong_instrument()
    {
        MatchingEngine engine(make_instrument());

        Order order =
            make_order(1, OrderSide::Buy, OrderType::Limit, 100, 10);

        order.instrument_id = 2;

        auto result = engine.submit_order(order);

        assert(!was_accepted(result));
        assert(result.trades.empty());
        assert(result.reports.size() == 1);
        assert(result.reports[0].event_type == OrderEventType::Rejected);

        std::cout << "[PASS] Wrong instrument rejection\n";
    }

    void test_invalid_quantity()
    {
        MatchingEngine engine(make_instrument());

        Order order =
            make_order(1, OrderSide::Buy, OrderType::Limit, 100, 0);

        auto result = engine.submit_order(order);

        assert(!was_accepted(result));
        assert(result.reports[0].event_type == OrderEventType::Rejected);

        std::cout << "[PASS] Invalid quantity rejection\n";
    }

    void test_invalid_limit_price()
    {
        MatchingEngine engine(make_instrument());

        Order order =
            make_order(1, OrderSide::Buy, OrderType::Limit, 0, 10);

        auto result = engine.submit_order(order);

        assert(!was_accepted(result));
        assert(result.reports[0].event_type == OrderEventType::Rejected);

        std::cout << "[PASS] Invalid limit price rejection\n";
    }

    // ------------------------------------------------------------
    // Order cancellation tests
    // ------------------------------------------------------------

    void test_cancel_active_buy_order()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Buy, OrderType::Limit, 100, 10));

        auto result = engine.cancel_order(1, 1, 5001);

        assert(was_accepted(result));
        assert(result.trades.empty());
        assert(result.reports.size() == 1);

        const auto &report = result.reports[0];

        assert(report.event_type == OrderEventType::Cancelled);
        assert(report.order_status == OrderStatus::Cancelled);
        assert(report.leaves_quantity == 10);
        assert(report.cumulative_filled_quantity == 0);

        assert(engine.order_book().empty());
        assert(engine.order_book().best_bid_price() == std::nullopt);

        std::cout << "[PASS] Cancel active buy order\n";
    }

    void test_cancel_active_sell_order()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 105, 8));

        auto result = engine.cancel_order(1, 1, 5001);

        assert(was_accepted(result));
        assert(result.reports.size() == 1);

        const auto &report = result.reports[0];

        assert(report.event_type == OrderEventType::Cancelled);
        assert(report.order_status == OrderStatus::Cancelled);
        assert(report.leaves_quantity == 8);

        assert(engine.order_book().empty());
        assert(engine.order_book().best_ask_price() == std::nullopt);

        std::cout << "[PASS] Cancel active sell order\n";
    }

    void test_cancel_partially_filled_order()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 100, 5));

        engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 100, 10));

        const Order *partially_filled =
            engine.order_book().find_order(2);

        assert(partially_filled != nullptr);
        assert(partially_filled->remaining_quantity == 5);

        auto result = engine.cancel_order(2, 2, 5002);

        assert(was_accepted(result));
        assert(result.reports.size() == 1);

        const auto &report = result.reports[0];

        assert(report.event_type == OrderEventType::Cancelled);
        assert(report.order_status == OrderStatus::Cancelled);
        assert(report.last_fill_quantity == 0);
        assert(report.cumulative_filled_quantity == 5);
        assert(report.leaves_quantity == 5);

        assert(engine.order_book().empty());

        std::cout << "[PASS] Cancel partially filled order\n";
    }

    void test_cancel_unknown_order()
    {
        MatchingEngine engine(make_instrument());

        auto result = engine.cancel_order(999, 1, 5003);

        assert(!was_accepted(result));
        assert(result.trades.empty());
        assert(result.reports.size() == 1);

        assert(result.reports[0].event_type == OrderEventType::Rejected);
        assert(!result.reports[0].order_status.has_value());

        assert(engine.order_book().empty());

        std::cout << "[PASS] Reject cancellation of unknown order\n";
    }

    void test_cancel_same_order_twice()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Buy, OrderType::Limit, 100, 10));

        auto first_result = engine.cancel_order(1, 1, 5001);

        assert(was_accepted(first_result));

        auto second_result = engine.cancel_order(1, 1, 5002);

        assert(!was_accepted(second_result));
        assert(second_result.reports.size() == 1);
        assert(second_result.reports[0].event_type == OrderEventType::Rejected);

        assert(engine.order_book().empty());

        std::cout << "[PASS] Reject duplicate cancellation\n";
    }

    void test_cancellation_preserves_fifo_priority()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 100, 5));

        engine.submit_order(
            make_order(2, OrderSide::Sell, OrderType::Limit, 100, 5));

        engine.submit_order(
            make_order(3, OrderSide::Sell, OrderType::Limit, 100, 5));

        auto cancel_result = engine.cancel_order(1, 1, 5001);

        assert(was_accepted(cancel_result));
        assert(engine.order_book().size() == 2);

        auto match_result = engine.submit_order(
            make_order(4, OrderSide::Buy, OrderType::Limit, 100, 5));

        assert(match_result.trades.size() == 1);

        // Order 2 was the oldest remaining order.
        assert(match_result.trades[0].sell_order_id == 2);

        assert(engine.order_book().find_order(1) == nullptr);
        assert(engine.order_book().find_order(2) == nullptr);
        assert(engine.order_book().find_order(3) != nullptr);

        std::cout << "[PASS] Cancellation preserves FIFO priority\n";
    }

    void test_cancellation_updates_price_levels()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Buy, OrderType::Limit, 100, 10));

        engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 105, 20));

        engine.submit_order(
            make_order(3, OrderSide::Sell, OrderType::Limit, 110, 15));

        assert(engine.order_book().best_bid_price() == 105);
        assert(engine.order_book().best_ask_price() == 110);

        auto result = engine.cancel_order(2, 2, 5002);

        assert(was_accepted(result));
        assert(engine.order_book().size() == 2);

        // Removing the best bid should expose the next bid.
        assert(engine.order_book().best_bid_price() == 100);

        // The ask should remain unchanged.
        assert(engine.order_book().best_ask_price() == 110);

        assert(engine.order_book().find_order(2) == nullptr);
        assert(engine.order_book().find_order(1) != nullptr);
        assert(engine.order_book().find_order(3) != nullptr);

        std::cout << "[PASS] Cancellation updates price levels\n";
    }

    void test_modify_quantity_reduction_preserves_fifo()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Buy, OrderType::Limit, 100, 10));

        engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 100, 10));

        auto result = engine.modify_order(1, 1, 5101, 100, 5);

        assert(was_accepted(result));
        assert(result.trades.empty());

        // Reducing quantity at the same price must preserve priority.
        assert(engine.order_book().best_order(OrderSide::Buy)->id == 1);

        const Order *modified = engine.order_book().find_order(1);

        assert(modified != nullptr);
        assert(modified->original_quantity == 5);
        assert(modified->remaining_quantity == 5);

        assert(result.reports.size() == 1);
        assert(result.reports[0].event_type == OrderEventType::Modified);

        std::cout << "[PASS] Modification reduction preserves FIFO\n";
    }

    void test_modify_quantity_increase_loses_fifo()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Buy, OrderType::Limit, 100, 5));

        engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 100, 5));

        auto result = engine.modify_order(1, 1, 5102, 100, 10);

        assert(was_accepted(result));

        // Increasing quantity at the same price loses priority.
        assert(engine.order_book().best_order(OrderSide::Buy)->id == 2);

        const Order *modified = engine.order_book().find_order(1);

        assert(modified != nullptr);
        assert(modified->original_quantity == 10);
        assert(modified->remaining_quantity == 10);

        std::cout << "[PASS] Modification increase loses FIFO\n";
    }

    void test_modify_price_loses_fifo()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Buy, OrderType::Limit, 100, 10));

        engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 100, 10));

        auto result = engine.modify_order(1, 1, 5103, 105, 10);

        assert(was_accepted(result));
        assert(result.trades.empty());

        assert(engine.order_book().best_bid_price() == 105);
        assert(engine.order_book().best_order(OrderSide::Buy)->id == 1);

        const Order *modified = engine.order_book().find_order(1);

        assert(modified != nullptr);
        assert(modified->limit_price == 105);

        std::cout << "[PASS] Modification price change\n";
    }

    void test_modify_partially_filled_order()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 100, 5));

        engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 100, 10));

        const Order *before = engine.order_book().find_order(2);

        assert(before != nullptr);
        assert(before->original_quantity == 10);
        assert(before->remaining_quantity == 5);

        auto result = engine.modify_order(2, 2, 5104, 100, 12);

        assert(was_accepted(result));
        assert(result.trades.empty());

        const Order *after = engine.order_book().find_order(2);

        assert(after != nullptr);
        assert(after->original_quantity == 12);
        assert(after->remaining_quantity == 7);
        assert(after->status == OrderStatus::PartiallyFilled);

        assert(result.reports.size() == 1);
        assert(result.reports[0].event_type == OrderEventType::Modified);
        assert(result.reports[0].cumulative_filled_quantity == 5);
        assert(result.reports[0].leaves_quantity == 7);

        std::cout << "[PASS] Modification of partially filled order\n";
    }

    void test_modify_below_filled_quantity_is_rejected()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 100, 5));

        engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 100, 10));

        auto result = engine.modify_order(2, 2, 5105, 100, 4);

        assert(!was_accepted(result));
        assert(result.trades.empty());
        assert(result.reports.size() == 1);
        assert(result.reports[0].event_type == OrderEventType::Rejected);

        // The original order must remain unchanged.
        const Order *order = engine.order_book().find_order(2);

        assert(order != nullptr);
        assert(order->original_quantity == 10);
        assert(order->remaining_quantity == 5);

        std::cout << "[PASS] Reject modification below filled quantity\n";
    }

    void test_modify_to_filled_quantity_cancels_remainder()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 100, 5));

        engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 100, 10));

        auto result = engine.modify_order(2, 2, 5106, 100, 5);

        assert(was_accepted(result));
        assert(result.trades.empty());
        assert(result.reports.size() == 1);

        const ExecutionReport &report = result.reports[0];

        assert(report.event_type == OrderEventType::Cancelled);
        assert(report.order_status == OrderStatus::Cancelled);
        assert(report.cumulative_filled_quantity == 5);
        assert(report.leaves_quantity == 5);

        assert(engine.order_book().find_order(2) == nullptr);
        assert(engine.order_book().size() == 0);

        std::cout << "[PASS] Modification to filled quantity cancels remainder\n";
    }

    void test_modify_price_crosses_and_matches()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Sell, OrderType::Limit, 100, 5));

        engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 99, 10));

        // The existing buy order becomes marketable at price 101.
        auto result = engine.modify_order(2, 2, 5107, 101, 10);

        assert(was_accepted(result));
        assert(result.trades.size() == 1);

        const Trade &trade = result.trades[0];

        assert(trade.buy_order_id == 2);
        assert(trade.sell_order_id == 1);
        assert(trade.execution_price == 100);
        assert(trade.executed_quantity == 5);

        // The remaining quantity should rest at the modified price.
        const Order *remaining = engine.order_book().find_order(2);

        assert(remaining != nullptr);
        assert(remaining->limit_price == 101);
        assert(remaining->original_quantity == 10);
        assert(remaining->remaining_quantity == 5);
        assert(remaining->status == OrderStatus::PartiallyFilled);

        assert(engine.order_book().find_order(1) == nullptr);
        assert(engine.order_book().best_bid_price() == 101);
        assert(!engine.order_book().best_ask_price().has_value());

        std::cout << "[PASS] Modified price crosses and matches\n";
    }

    void test_modify_unknown_order()
    {
        MatchingEngine engine(make_instrument());

        auto result = engine.modify_order(999, 1, 5108, 100, 10);

        assert(!was_accepted(result));
        assert(result.trades.empty());
        assert(result.reports.size() == 1);
        assert(result.reports[0].event_type == OrderEventType::Rejected);

        assert(engine.order_book().empty());

        std::cout << "[PASS] Reject modification of unknown order\n";
    }


    void test_self_trade_cancels_incoming_order()
    {
        MatchingEngine engine(make_instrument());
        engine.submit_order(make_order(1, OrderSide::Sell, OrderType::Limit, 100, 5, 7));

        auto result = engine.submit_order(
            make_order(2, OrderSide::Buy, OrderType::Limit, 100, 5, 7));

        assert(result.trades.empty());
        assert(engine.order_book().find_order(1) != nullptr);
        assert(engine.order_book().find_order(2) == nullptr);
        assert(result.reports.back().event_type == OrderEventType::Cancelled);
        assert(result.reports.back().leaves_quantity == 5);
    }

    void test_self_trade_after_partial_fill_cancels_remainder()
    {
        MatchingEngine engine(make_instrument());
        engine.submit_order(make_order(1, OrderSide::Sell, OrderType::Limit, 99, 2, 10));
        engine.submit_order(make_order(2, OrderSide::Sell, OrderType::Limit, 100, 5, 20));
        auto result = engine.submit_order(
            make_order(3, OrderSide::Buy, OrderType::Limit, 100, 6, 20));

        assert(result.trades.size() == 1);
        assert(result.trades[0].executed_quantity == 2);
        assert(engine.order_book().find_order(2) != nullptr);
        assert(engine.order_book().find_order(3) == nullptr);
        assert(result.reports.back().event_type == OrderEventType::Cancelled);
        assert(result.reports.back().cumulative_filled_quantity == 2);
        assert(result.reports.back().leaves_quantity == 4);
    }

    void test_self_trade_during_marketable_modification()
    {
        MatchingEngine engine(make_instrument());
        engine.submit_order(make_order(1, OrderSide::Sell, OrderType::Limit, 100, 5, 42));
        engine.submit_order(make_order(2, OrderSide::Buy, OrderType::Limit, 99, 5, 42));

        auto result = engine.modify_order(2, 42, 5201, 100, 5);

        assert(result.trades.empty());
        assert(engine.order_book().find_order(1) != nullptr);
        assert(engine.order_book().find_order(2) == nullptr);
        assert(result.reports.back().event_type == OrderEventType::Cancelled);
        assert(result.reports.back().leaves_quantity == 5);
    }



    void test_client_cannot_cancel_another_clients_order()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Buy, OrderType::Limit, 100, 10, 7));

        auto result = engine.cancel_order(1, 8, 9001);

        assert(!was_accepted(result));
        assert(result.trades.empty());
        assert(result.reports.size() == 1);
        assert(result.reports[0].event_type == OrderEventType::Rejected);
        assert(result.reports[0].client_id == 8);
        assert(result.reports[0].client_request_id == 9001);

        const Order *order = engine.order_book().find_order(1);
        assert(order != nullptr);
        assert(order->client_id == 7);
        assert(order->remaining_quantity == 10);

        std::cout << "[PASS] Client cannot cancel another client's order\n";
    }

    void test_client_cannot_modify_another_clients_order()
    {
        MatchingEngine engine(make_instrument());

        engine.submit_order(
            make_order(1, OrderSide::Buy, OrderType::Limit, 100, 10, 7));

        auto result = engine.modify_order(1, 8, 9002, 101, 15);

        assert(!was_accepted(result));
        assert(result.trades.empty());
        assert(result.reports.size() == 1);
        assert(result.reports[0].event_type == OrderEventType::Rejected);
        assert(result.reports[0].client_id == 8);
        assert(result.reports[0].client_request_id == 9002);

        const Order *order = engine.order_book().find_order(1);
        assert(order != nullptr);
        assert(order->client_id == 7);
        assert(order->limit_price == 100);
        assert(order->original_quantity == 10);
        assert(order->remaining_quantity == 10);

        std::cout << "[PASS] Client cannot modify another client's order\n";
    }

}

int main()
{
    std::cout << "\nRunning MatchingEngine tests...\n\n";

    test_limit_order_rests();
    test_exact_price_match();
    test_partial_fill();
    test_price_priority();
    test_fifo_priority();
    test_market_order_remainder();
    test_non_crossing_limit_order();
    test_wrong_instrument();
    test_invalid_quantity();
    test_invalid_limit_price();
    test_cancel_active_buy_order();
    test_cancel_active_sell_order();
    test_cancel_partially_filled_order();
    test_cancel_unknown_order();
    test_cancel_same_order_twice();
    test_cancellation_preserves_fifo_priority();
    test_cancellation_updates_price_levels();
    test_modify_quantity_reduction_preserves_fifo();
    test_modify_quantity_increase_loses_fifo();
    test_modify_price_loses_fifo();
    test_modify_partially_filled_order();
    test_modify_below_filled_quantity_is_rejected();
    test_modify_to_filled_quantity_cancels_remainder();
    test_modify_price_crosses_and_matches();
    test_modify_unknown_order();
    test_self_trade_cancels_incoming_order();
    test_self_trade_after_partial_fill_cancels_remainder();
    test_self_trade_during_marketable_modification();
    test_client_cannot_cancel_another_clients_order();
    test_client_cannot_modify_another_clients_order();

    std::cout << "\nAll MatchingEngine tests passed.\n";

    return 0;
}
