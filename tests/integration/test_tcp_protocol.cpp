
#include "network/protocol.h"
#include "network/tcp_server.h"

#include <iostream>
#include <string>
#include <variant>

void print_message(const ProtocolMessage &message)
{
    std::visit(
        [](const auto &request)
        {
            using T = std::decay_t<decltype(request)>;

            if constexpr (std::is_same_v<T, NewOrderRequest>)
            {
                std::cout << "NEW ORDER\n"
                          << "  Order ID: " << request.order_id << '\n'
                          << "  Client Request ID: " << request.client_request_id << '\n'
                          << "  Side: "
                          << (request.side == exchange::OrderSide::Buy ? "BUY" : "SELL")
                          << '\n'
                          << "  Type: "
                          << (request.type == exchange::OrderType::Limit ? "LIMIT" : "MARKET")
                          << '\n'
                          << "  Price: ";

                if (request.limit_price.has_value())
                {
                    std::cout << *request.limit_price << '\n';
                }
                else
                {
                    std::cout << "MARKET\n";
                }

                std::cout << "  Quantity: " << request.quantity << '\n';
            }
            else if constexpr (std::is_same_v<T, CancelOrderRequest>)
            {
                std::cout << "CANCEL ORDER\n"
                          << "  Order ID: " << request.order_id << '\n'
                          << "  Client Request ID: " << request.client_request_id << '\n';
            }
            else if constexpr (std::is_same_v<T, ModifyOrderRequest>)
            {
                std::cout << "MODIFY ORDER\n"
                          << "  Order ID: " << request.order_id << '\n'
                          << "  Client Request ID: " << request.client_request_id << '\n'
                          << "  New Price: " << request.new_price << '\n'
                          << "  New Total Quantity: " << request.new_total_quantity << '\n';
            }
        },
        message);
}

int main()
{
    constexpr int PORT = 9000;

    TCPServer server("127.0.0.1", PORT);
    Protocol protocol;

    try
    {
        server.start();

        std::cout << "TCP test server listening on port " << PORT << '\n';
        std::cout << "Waiting for client...\n";

        server.accept_client();

        std::cout << "Client connected.\n";

        while (server.is_running() && server.has_client())
        {
            std::string data = server.receive_message();

            if (data.empty())
            {
                std::cout << "Client disconnected.\n";
                break;
            }

            try
            {
                const auto messages = protocol.decode(data);

                for (const auto &message : messages)
                {
                    print_message(message);
                }
            }
            catch (const std::exception &error)
            {
                std::cerr << "Protocol error: " << error.what() << '\n';
            }
        }
    }
    catch (const std::exception &error)
    {
        std::cerr << "Server error: " << error.what() << '\n';
    }

    server.stop();
    return 0;
}
