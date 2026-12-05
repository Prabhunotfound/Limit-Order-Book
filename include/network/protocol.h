
#ifndef PROTOCOL_H
#define PROTOCOL_H

#include "order-book/types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <variant>
#include <vector>

struct NewOrderRequest
{
    exchange::OrderId order_id;
    exchange::ClientRequestId client_request_id;
    exchange::OrderSide side;
    exchange::OrderType type;
    std::optional<exchange::Price> limit_price;
    exchange::Quantity quantity;
};

struct CancelOrderRequest
{
    exchange::OrderId order_id;
    exchange::ClientRequestId client_request_id;
};

struct ModifyOrderRequest
{
    exchange::OrderId order_id;
    exchange::ClientRequestId client_request_id;
    exchange::Price new_price;
    exchange::Quantity new_total_quantity;
};

using ProtocolMessage = std::variant<
    NewOrderRequest,
    CancelOrderRequest,
    ModifyOrderRequest>;

class Protocol
{
public:
    explicit Protocol(std::size_t max_message_size = 4096);

    std::vector<ProtocolMessage> decode(const std::string &data);

    void reset() noexcept;

private:
    std::string buffer_;
    std::size_t max_message_size_;

    ProtocolMessage parse_message(const std::string &message) const;
};

#endif
