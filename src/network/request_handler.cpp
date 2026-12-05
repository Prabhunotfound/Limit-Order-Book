
#include "network/request_handler.h"

#include <type_traits>
#include <utility>

namespace network
{
    RequestHandler::RequestHandler(
        exchange::MatchingEngine &engine,
        exchange::ClientId client_id)
        : engine_(engine), client_id_(client_id)
    {
    }

    exchange::OrderProcessingResult RequestHandler::handle(const ProtocolMessage &message)
    {
        return std::visit(
            [this](const auto &request) -> exchange::OrderProcessingResult
            {
                using T = std::decay_t<decltype(request)>;

                if constexpr (std::is_same_v<T, NewOrderRequest>)
                {
                    exchange::Order order;

                    order.id = request.order_id;
                    order.client_id = client_id_;
                    order.client_request_id = request.client_request_id;
                    order.instrument_id = engine_.instrument().id;
                    order.side = request.side;
                    order.type = request.type;
                    order.limit_price = request.limit_price;
                    order.original_quantity = request.quantity;
                    order.remaining_quantity = request.quantity;
                    order.status = exchange::OrderStatus::Open;

                    return engine_.submit_order(order);
                }
                else if constexpr (std::is_same_v<T, CancelOrderRequest>)
                {
                    return engine_.cancel_order(
                        request.order_id,
                        client_id_,
                        request.client_request_id);
                }
                else if constexpr (std::is_same_v<T, ModifyOrderRequest>)
                {
                    return engine_.modify_order(
                        request.order_id,
                        client_id_,
                        request.client_request_id,
                        request.new_price,
                        request.new_total_quantity);
                }
            },
            message);
    }
}
