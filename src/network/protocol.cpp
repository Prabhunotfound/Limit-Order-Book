
#include "network/protocol.h"

#include <charconv>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

namespace
{
    template <typename T>
    T parse_integer(const std::string &field, const std::string &field_name)
    {
        T value{};

        const char *begin = field.data();
        const char *end = begin + field.size();

        const auto [ptr, error] = std::from_chars(begin, end, value);

        if (error != std::errc{} || ptr != end)
            throw std::invalid_argument("Invalid " + field_name + ": " + field);

        return value;
    }

    std::vector<std::string> split_fields(const std::string &message)
    {
        std::vector<std::string> fields;
        std::size_t start = 0;

        while (true)
        {
            const std::size_t comma_pos = message.find(',', start);

            if (comma_pos == std::string::npos)
            {
                fields.push_back(message.substr(start));
                break;
            }

            fields.push_back(message.substr(start, comma_pos - start));
            start = comma_pos + 1;
        }

        for (const auto &field : fields)
        {
            if (field.empty())
                throw std::invalid_argument("Message contains an empty field");
        }

        return fields;
    }

    exchange::OrderSide parse_side(const std::string &field)
    {
        if (field == "BUY")
            return exchange::OrderSide::Buy;

        if (field == "SELL")
            return exchange::OrderSide::Sell;

        throw std::invalid_argument("Invalid order side: " + field);
    }

    exchange::OrderType parse_order_type(const std::string &field)
    {
        if (field == "LIMIT")
            return exchange::OrderType::Limit;

        if (field == "MARKET")
            return exchange::OrderType::Market;

        throw std::invalid_argument("Invalid order type: " + field);
    }
}

Protocol::Protocol(std::size_t max_message_size)
    : max_message_size_(max_message_size)
{
    if (max_message_size_ == 0)
        throw std::invalid_argument("Maximum message size cannot be zero");
}

std::vector<ProtocolMessage> Protocol::decode(const std::string &data)
{
    std::vector<ProtocolMessage> messages;

    buffer_ += data;

    std::size_t newline_pos = 0;

    while ((newline_pos = buffer_.find('\n')) != std::string::npos)
    {
        if (newline_pos > max_message_size_)
        {
            reset();
            throw std::length_error("Incoming message exceeds maximum size");
        }

        std::string raw_message = buffer_.substr(0, newline_pos);
        buffer_.erase(0, newline_pos + 1);

        if (!raw_message.empty() && raw_message.back() == '\r')
            raw_message.pop_back();

        if (raw_message.empty())
            continue;

        try
        {
            messages.push_back(parse_message(raw_message));
        }
        catch (...)
        {
            reset();
            throw;
        }
    }

    if (buffer_.size() > max_message_size_)
    {
        reset();
        throw std::length_error("Incoming message exceeds maximum size");
    }

    return messages;
}

ProtocolMessage Protocol::parse_message(const std::string &message) const
{
    const std::vector<std::string> fields = split_fields(message);

    if (fields[0] == "NEW")
    {
        if (fields.size() != 7)
            throw std::invalid_argument("NEW requires 7 fields");

        const auto order_id =
            parse_integer<exchange::OrderId>(fields[1], "order ID");

        const auto request_id =
            parse_integer<exchange::ClientRequestId>(fields[2], "client request ID");

        const auto side = parse_side(fields[3]);
        const auto type = parse_order_type(fields[4]);

        std::optional<exchange::Price> price;

        if (type == exchange::OrderType::Limit)
        {
            const auto parsed_price =
                parse_integer<exchange::Price>(fields[5], "limit price");

            if (parsed_price <= 0)
                throw std::invalid_argument("Limit price must be positive");

            price = parsed_price;
        }
        else if (fields[5] != "-")
        {
            throw std::invalid_argument("Market order price must be '-'");
        }

        const auto quantity =
            parse_integer<exchange::Quantity>(fields[6], "quantity");

        if (order_id == 0 || request_id == 0 || quantity == 0)
            throw std::invalid_argument("Order ID, request ID and quantity must be positive");

        return NewOrderRequest{
            order_id, request_id, side, type, price, quantity};
    }

    if (fields[0] == "CANCEL")
    {
        if (fields.size() != 3)
            throw std::invalid_argument("CANCEL requires 3 fields");

        const auto order_id =
            parse_integer<exchange::OrderId>(fields[1], "order ID");

        const auto request_id =
            parse_integer<exchange::ClientRequestId>(fields[2], "client request ID");

        if (order_id == 0 || request_id == 0)
            throw std::invalid_argument("Order ID and request ID must be positive");

        return CancelOrderRequest{order_id, request_id};
    }

    if (fields[0] == "MODIFY")
    {
        if (fields.size() != 5)
            throw std::invalid_argument("MODIFY requires 5 fields");

        const auto order_id =
            parse_integer<exchange::OrderId>(fields[1], "order ID");

        const auto request_id =
            parse_integer<exchange::ClientRequestId>(fields[2], "client request ID");

        const auto new_price =
            parse_integer<exchange::Price>(fields[3], "new price");

        const auto new_quantity =
            parse_integer<exchange::Quantity>(fields[4], "new total quantity");

        if (order_id == 0 || request_id == 0)
            throw std::invalid_argument("Order ID and request ID must be positive");

        if (new_price <= 0 || new_quantity == 0)
            throw std::invalid_argument("Modification price and quantity must be positive");

        return ModifyOrderRequest{
            order_id, request_id, new_price, new_quantity};
    }

    throw std::invalid_argument("Unknown message command: " + fields[0]);
}

void Protocol::reset() noexcept
{
    buffer_.clear();
}
