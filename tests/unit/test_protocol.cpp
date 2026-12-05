
#include "network/protocol.h"

#include <cassert>
#include <iostream>
#include <stdexcept>
#include <string>
#include <variant>

void test_new_limit_order()
{
    Protocol protocol;

    auto messages = protocol.decode("NEW,101,5001,BUY,LIMIT,50000,10\n");

    assert(messages.size() == 1);

    const auto &request = std::get<NewOrderRequest>(messages[0]);

    assert(request.order_id == 101);
    assert(request.client_request_id == 5001);
    assert(request.side == exchange::OrderSide::Buy);
    assert(request.type == exchange::OrderType::Limit);
    assert(request.limit_price == 50000);
    assert(request.quantity == 10);

    std::cout << "[PASS] New limit order\n";
}

void test_new_market_order()
{
    Protocol protocol;

    auto messages = protocol.decode("NEW,102,5002,SELL,MARKET,-,5\n");

    assert(messages.size() == 1);

    const auto &request = std::get<NewOrderRequest>(messages[0]);

    assert(request.order_id == 102);
    assert(request.client_request_id == 5002);
    assert(request.side == exchange::OrderSide::Sell);
    assert(request.type == exchange::OrderType::Market);
    assert(!request.limit_price.has_value());
    assert(request.quantity == 5);

    std::cout << "[PASS] New market order\n";
}

void test_cancel_order()
{
    Protocol protocol;

    auto messages = protocol.decode("CANCEL,101,5003\n");

    assert(messages.size() == 1);

    const auto &request = std::get<CancelOrderRequest>(messages[0]);

    assert(request.order_id == 101);
    assert(request.client_request_id == 5003);

    std::cout << "[PASS] Cancel order\n";
}

void test_modify_order()
{
    Protocol protocol;

    auto messages = protocol.decode("MODIFY,101,5004,51000,15\n");

    assert(messages.size() == 1);

    const auto &request = std::get<ModifyOrderRequest>(messages[0]);

    assert(request.order_id == 101);
    assert(request.client_request_id == 5004);
    assert(request.new_price == 51000);
    assert(request.new_total_quantity == 15);

    std::cout << "[PASS] Modify order\n";
}

void test_multiple_messages()
{
    Protocol protocol;

    auto messages = protocol.decode(
        "NEW,101,5001,BUY,LIMIT,50000,10\n"
        "CANCEL,101,5002\n"
        "MODIFY,102,5003,51000,5\n");

    assert(messages.size() == 3);

    assert(std::holds_alternative<NewOrderRequest>(messages[0]));
    assert(std::holds_alternative<CancelOrderRequest>(messages[1]));
    assert(std::holds_alternative<ModifyOrderRequest>(messages[2]));

    std::cout << "[PASS] Multiple messages\n";
}

void test_fragmented_message()
{
    Protocol protocol;

    auto first = protocol.decode("NEW,101,5001,BUY,LIMIT");
    assert(first.empty());

    auto second = protocol.decode(",50000,10\n");

    assert(second.size() == 1);

    const auto &request = std::get<NewOrderRequest>(second[0]);

    assert(request.order_id == 101);
    assert(request.limit_price == 50000);
    assert(request.quantity == 10);

    std::cout << "[PASS] Fragmented message\n";
}

void test_message_split_across_three_receives()
{
    Protocol protocol;

    auto first = protocol.decode("CANCEL,");
    auto second = protocol.decode("101,5003");
    auto third = protocol.decode("\n");

    assert(first.empty());
    assert(second.empty());
    assert(third.size() == 1);

    const auto &request = std::get<CancelOrderRequest>(third[0]);

    assert(request.order_id == 101);
    assert(request.client_request_id == 5003);

    std::cout << "[PASS] Message split across three receives\n";
}

void test_carriage_return_line_feed()
{
    Protocol protocol;

    auto messages = protocol.decode("CANCEL,101,5003\r\n");

    assert(messages.size() == 1);
    assert(std::holds_alternative<CancelOrderRequest>(messages[0]));

    std::cout << "[PASS] CRLF handling\n";
}

void test_empty_lines_are_ignored()
{
    Protocol protocol;

    auto messages = protocol.decode("\n\nCANCEL,101,5003\n\n");

    assert(messages.size() == 1);
    assert(std::holds_alternative<CancelOrderRequest>(messages[0]));

    std::cout << "[PASS] Empty lines\n";
}

void test_unknown_command()
{
    Protocol protocol;

    bool exception_thrown = false;

    try
    {
        protocol.decode("UNKNOWN,101\n");
    }
    catch (const std::invalid_argument &)
    {
        exception_thrown = true;
    }

    assert(exception_thrown);

    std::cout << "[PASS] Unknown command rejection\n";
}

void test_incorrect_field_count()
{
    Protocol protocol;

    bool exception_thrown = false;

    try
    {
        protocol.decode("NEW,101,5001,BUY,LIMIT,50000\n");
    }
    catch (const std::invalid_argument &)
    {
        exception_thrown = true;
    }

    assert(exception_thrown);

    std::cout << "[PASS] Incorrect field count rejection\n";
}

void test_invalid_order_side()
{
    Protocol protocol;

    bool exception_thrown = false;

    try
    {
        protocol.decode("NEW,101,5001,HOLD,LIMIT,50000,10\n");
    }
    catch (const std::invalid_argument &)
    {
        exception_thrown = true;
    }

    assert(exception_thrown);

    std::cout << "[PASS] Invalid order side rejection\n";
}

void test_invalid_order_type()
{
    Protocol protocol;

    bool exception_thrown = false;

    try
    {
        protocol.decode("NEW,101,5001,BUY,STOP,50000,10\n");
    }
    catch (const std::invalid_argument &)
    {
        exception_thrown = true;
    }

    assert(exception_thrown);

    std::cout << "[PASS] Invalid order type rejection\n";
}

void test_invalid_numeric_field()
{
    Protocol protocol;

    bool exception_thrown = false;

    try
    {
        protocol.decode("NEW,ABC,5001,BUY,LIMIT,50000,10\n");
    }
    catch (const std::invalid_argument &)
    {
        exception_thrown = true;
    }

    assert(exception_thrown);

    std::cout << "[PASS] Invalid numeric field rejection\n";
}

void test_market_order_price()
{
    Protocol protocol;

    bool exception_thrown = false;

    try
    {
        protocol.decode("NEW,101,5001,BUY,MARKET,50000,10\n");
    }
    catch (const std::invalid_argument &)
    {
        exception_thrown = true;
    }

    assert(exception_thrown);

    std::cout << "[PASS] Market order price validation\n";
}

void test_empty_field()
{
    Protocol protocol;

    bool exception_thrown = false;

    try
    {
        protocol.decode("CANCEL,101,\n");
    }
    catch (const std::invalid_argument &)
    {
        exception_thrown = true;
    }

    assert(exception_thrown);

    std::cout << "[PASS] Empty field rejection\n";
}

void test_oversized_message()
{
    Protocol protocol(10);

    bool exception_thrown = false;

    try
    {
        protocol.decode("CANCEL,123456789,1\n");
    }
    catch (const std::length_error &)
    {
        exception_thrown = true;
    }

    assert(exception_thrown);

    std::cout << "[PASS] Oversized message rejection\n";
}

void test_reset()
{
    Protocol protocol;

    auto first = protocol.decode("CANCEL,");
    assert(first.empty());

    protocol.reset();

    auto second = protocol.decode("CANCEL,101,5003\n");

    assert(second.size() == 1);

    const auto &request = std::get<CancelOrderRequest>(second[0]);

    assert(request.order_id == 101);
    assert(request.client_request_id == 5003);

    std::cout << "[PASS] Buffer reset\n";
}

int main()
{
    test_new_limit_order();
    test_new_market_order();
    test_cancel_order();
    test_modify_order();
    test_multiple_messages();
    test_fragmented_message();
    test_message_split_across_three_receives();
    test_carriage_return_line_feed();
    test_empty_lines_are_ignored();
    test_unknown_command();
    test_incorrect_field_count();
    test_invalid_order_side();
    test_invalid_order_type();
    test_invalid_numeric_field();
    test_market_order_price();
    test_empty_field();
    test_oversized_message();
    test_reset();

    std::cout << "\nAll 18 Protocol tests passed.\n";

    return 0;
}
