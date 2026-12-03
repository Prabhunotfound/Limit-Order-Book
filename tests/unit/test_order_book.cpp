#include "order_book.h"

#include <cassert>
#include <iostream>

using namespace exchange;

namespace
{

    Order make_order(
        OrderId id,
        OrderSide side,
        Price price,
        Quantity quantity)
    {
        return Order{
            id,                // id
            1,                 // client_id
            id,                // client_request_id
            1,                 // instrument_id
            side,              // side
            OrderType::Limit,  // type
            price,             // limit_price
            quantity,          // original_quantity
            quantity,          // remaining_quantity
            OrderStatus::Open  // status
        };
    }

    void test_insert_and_best_prices()
    {
        OrderBook book;

        assert(book.add_order(
            make_order(1, OrderSide::Buy, 100, 10)));

        assert(book.add_order(
            make_order(2, OrderSide::Buy, 105, 5)));

        assert(book.add_order(
            make_order(3, OrderSide::Sell, 110, 8)));

        assert(book.add_order(
            make_order(4, OrderSide::Sell, 108, 6)));

        assert(book.size() == 4);
        assert(book.best_bid_price() == 105);
        assert(book.best_ask_price() == 108);

        std::cout << "[PASS] Insert and best prices\n";
    }

    void test_price_priority()
    {
        OrderBook book;

        book.add_order(make_order(1, OrderSide::Buy, 100, 10));
        book.add_order(make_order(2, OrderSide::Buy, 105, 10));

        book.add_order(make_order(3, OrderSide::Sell, 110, 10));
        book.add_order(make_order(4, OrderSide::Sell, 108, 10));

        assert(book.best_order(OrderSide::Buy)->id == 2);
        assert(book.best_order(OrderSide::Sell)->id == 4);

        std::cout << "[PASS] Price priority\n";
    }

    void test_fifo_priority()
    {
        OrderBook book;

        book.add_order(make_order(1, OrderSide::Buy, 100, 10));
        book.add_order(make_order(2, OrderSide::Buy, 100, 10));
        book.add_order(make_order(3, OrderSide::Buy, 100, 10));

        assert(book.best_order(OrderSide::Buy)->id == 1);

        book.remove_order(1);

        assert(book.best_order(OrderSide::Buy)->id == 2);

        book.remove_order(2);

        assert(book.best_order(OrderSide::Buy)->id == 3);

        std::cout << "[PASS] FIFO priority\n";
    }

    void test_find_order()
    {
        OrderBook book;

        book.add_order(make_order(10, OrderSide::Buy, 100, 20));

        Order *order = book.find_order(10);

        assert(order != nullptr);
        assert(order->id == 10);
        assert(order->remaining_quantity == 20);

        assert(book.find_order(999) == nullptr);

        std::cout << "[PASS] Find order\n";
    }

    void test_remove_order()
    {
        OrderBook book;

        book.add_order(make_order(1, OrderSide::Buy, 100, 10));

        assert(book.remove_order(1));
        assert(book.find_order(1) == nullptr);
        assert(book.empty());
        assert(!book.remove_order(1));

        std::cout << "[PASS] Remove order\n";
    }

    void test_reduce_quantity()
    {
        OrderBook book;

        book.add_order(make_order(1, OrderSide::Buy, 100, 20));

        assert(book.reduce_order_quantity(1, 5));

        const Order *order = book.find_order(1);

        assert(order != nullptr);
        assert(order->remaining_quantity == 15);
        assert(order->status == OrderStatus::PartiallyFilled);

        assert(!book.reduce_order_quantity(1, 20));

        std::cout << "[PASS] Reduce quantity\n";
    }

    void test_full_quantity_reduction()
    {
        OrderBook book;

        book.add_order(make_order(1, OrderSide::Buy, 100, 10));

        assert(book.reduce_order_quantity(1, 10));

        assert(book.find_order(1) == nullptr);
        assert(book.empty());

        std::cout << "[PASS] Full quantity reduction\n";
    }

    void test_duplicate_order_id()
    {
        OrderBook book;

        assert(book.add_order(
            make_order(1, OrderSide::Buy, 100, 10)));

        assert(!book.add_order(
            make_order(1, OrderSide::Sell, 110, 10)));

        assert(book.size() == 1);

        std::cout << "[PASS] Duplicate order ID rejection\n";
    }

    void test_invalid_orders()
    {
        OrderBook book;

        Order market_order =
            make_order(1, OrderSide::Buy, 100, 10);
        market_order.type = OrderType::Market;

        Order zero_quantity =
            make_order(2, OrderSide::Buy, 100, 0);

        Order invalid_status =
            make_order(3, OrderSide::Buy, 100, 10);
        invalid_status.status = OrderStatus::Filled;

        Order invalid_quantity =
            make_order(4, OrderSide::Buy, 100, 10);
        invalid_quantity.original_quantity = 5;

        assert(!book.add_order(market_order));
        assert(!book.add_order(zero_quantity));
        assert(!book.add_order(invalid_status));
        assert(!book.add_order(invalid_quantity));

        assert(book.empty());

        std::cout << "[PASS] Invalid order rejection\n";
    }

    void test_empty_book()
    {
        OrderBook book;

        assert(book.empty());
        assert(book.size() == 0);
        assert(book.best_order(OrderSide::Buy) == nullptr);
        assert(book.best_order(OrderSide::Sell) == nullptr);
        assert(!book.best_bid_price().has_value());
        assert(!book.best_ask_price().has_value());

        std::cout << "[PASS] Empty book\n";
    }

    void test_price_level_cleanup()
    {
        OrderBook book;

        book.add_order(make_order(1, OrderSide::Buy, 105, 10));
        book.add_order(make_order(2, OrderSide::Buy, 105, 20));
        book.add_order(make_order(3, OrderSide::Buy, 100, 15));

        assert(book.best_bid_price() == 105);

        book.remove_order(1);
        assert(book.best_bid_price() == 105);

        book.remove_order(2);
        assert(book.best_bid_price() == 100);

        assert(book.size() == 1);

        std::cout << "[PASS] Price level cleanup\n";
    }

    void test_fifo_after_quantity_reduction()
    {
        OrderBook book;

        book.add_order(make_order(1, OrderSide::Buy, 100, 20));
        book.add_order(make_order(2, OrderSide::Buy, 100, 10));

        assert(book.reduce_order_quantity(1, 5));

        assert(book.best_order(OrderSide::Buy)->id == 1);
        assert(book.find_order(1)->remaining_quantity == 15);

        assert(book.remove_order(1));
        assert(book.best_order(OrderSide::Buy)->id == 2);

        std::cout << "[PASS] FIFO after quantity reduction\n";
    }

    void test_multiple_price_level_cleanup()
    {
        OrderBook book;

        book.add_order(make_order(1, OrderSide::Sell, 110, 10));
        book.add_order(make_order(2, OrderSide::Sell, 108, 10));
        book.add_order(make_order(3, OrderSide::Sell, 105, 10));

        assert(book.best_ask_price() == 105);

        book.remove_order(3);
        assert(book.best_ask_price() == 108);

        book.remove_order(2);
        assert(book.best_ask_price() == 110);

        book.remove_order(1);

        assert(!book.best_ask_price().has_value());
        assert(book.empty());

        std::cout << "[PASS] Multiple price level cleanup\n";
    }

    void test_modify_quantity_reduction_preserves_fifo()
    {
        OrderBook book;

        book.add_order(make_order(1, OrderSide::Buy, 100, 20));
        book.add_order(make_order(2, OrderSide::Buy, 100, 10));

        auto result = book.modify_order(1, 100, 15);

        assert(result == OrderModificationResult::Modified);
        assert(book.best_order(OrderSide::Buy)->id == 1);

        const Order *order = book.find_order(1);

        assert(order != nullptr);
        assert(order->original_quantity == 15);
        assert(order->remaining_quantity == 15);

        std::cout << "[PASS] Quantity reduction preserves FIFO\n";
    }

    void test_modify_quantity_increase_loses_fifo()
    {
        OrderBook book;

        book.add_order(make_order(1, OrderSide::Buy, 100, 10));
        book.add_order(make_order(2, OrderSide::Buy, 100, 10));

        auto result = book.modify_order(1, 100, 20);

        assert(result == OrderModificationResult::Modified);
        assert(book.best_order(OrderSide::Buy)->id == 2);

        const Order *order = book.find_order(1);

        assert(order != nullptr);
        assert(order->remaining_quantity == 20);

        std::cout << "[PASS] Quantity increase loses FIFO\n";
    }

    void test_modify_price_loses_fifo()
    {
        OrderBook book;

        book.add_order(make_order(1, OrderSide::Buy, 100, 10));
        book.add_order(make_order(2, OrderSide::Buy, 100, 10));

        auto result = book.modify_order(1, 105, 10);

        assert(result == OrderModificationResult::Modified);

        assert(book.best_bid_price() == 105);
        assert(book.best_order(OrderSide::Buy)->id == 1);

        const Order *order = book.find_order(1);

        assert(order != nullptr);
        assert(order->limit_price == 105);

        std::cout << "[PASS] Price modification loses old priority\n";
    }

    void test_modify_partially_filled_order()
    {
        OrderBook book;

        Order order = make_order(1, OrderSide::Buy, 100, 100);
        order.remaining_quantity = 70;
        order.status = OrderStatus::PartiallyFilled;

        assert(book.add_order(order));

        auto result = book.modify_order(1, 100, 80);

        assert(result == OrderModificationResult::Modified);

        const Order *modified = book.find_order(1);

        assert(modified != nullptr);
        assert(modified->original_quantity == 80);
        assert(modified->remaining_quantity == 50);
        assert(modified->status == OrderStatus::PartiallyFilled);

        std::cout << "[PASS] Modify partially filled order\n";
    }

    void test_modify_to_filled_quantity_removes_order()
    {
        OrderBook book;

        Order order = make_order(1, OrderSide::Buy, 100, 100);
        order.remaining_quantity = 70;
        order.status = OrderStatus::PartiallyFilled;

        assert(book.add_order(order));

        auto result = book.modify_order(1, 100, 30);

        assert(result == OrderModificationResult::Rejected);
        assert(book.find_order(1) != nullptr);
        assert(!book.empty());

        std::cout << "[PASS] OrderBook rejects zero-leaves modification\n";
    }

}

int main()
{
    std::cout << "\nRunning OrderBook tests...\n\n";

    test_insert_and_best_prices();
    test_price_priority();
    test_fifo_priority();
    test_find_order();
    test_remove_order();
    test_reduce_quantity();
    test_full_quantity_reduction();
    test_duplicate_order_id();
    test_invalid_orders();
    test_empty_book();
    test_price_level_cleanup();
    test_fifo_after_quantity_reduction();
    test_multiple_price_level_cleanup();
    test_modify_quantity_reduction_preserves_fifo();
    test_modify_quantity_increase_loses_fifo();
    test_modify_price_loses_fifo();
    test_modify_partially_filled_order();
    test_modify_to_filled_quantity_removes_order();

    std::cout << "\nAll OrderBook tests passed.\n";

    return 0;
}
