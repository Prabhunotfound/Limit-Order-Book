
#include "network/protocol.h"
#include "network/tcp_server.h"

#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <variant>

namespace
{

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

} // namespace

int main()
{
    constexpr std::uint16_t PORT = 19000;

    try
    {
        network::TCPServer server("127.0.0.1", PORT);
        Protocol protocol;

        server.start();

        std::cout << "TCP protocol test server listening on port " << PORT << '\n';
        std::cout << "Connect using: nc 127.0.0.1 " << PORT << '\n';
        std::cout << "Waiting for clients...\n";

        while (server.is_running())
        {
            const auto events = server.poll_events(1000);

            for (const auto &event : events)
            {
                switch (event.type)
                {
                case network::ClientEventType::Connected:
                    std::cout << "Client connected. FD: " << event.client_fd
                              << " | Active clients: " << server.client_count() << '\n';
                    break;

                case network::ClientEventType::Data:
                    std::cout << "\nReceived data from FD " << event.client_fd
                              << ": " << event.data << '\n';

                    try
                    {
                        const auto messages = protocol.decode(event.data);

                        for (const auto &message : messages)
                        {
                            print_message(message);
                        }
                    }
                    catch (const std::exception &error)
                    {
                        std::cerr << "Protocol error: " << error.what() << '\n';
                    }
                    break;

                case network::ClientEventType::Disconnected:
                    std::cout << "Client disconnected. FD: " << event.client_fd
                              << " | Active clients: " << server.client_count() << '\n';
                    break;

                case network::ClientEventType::Error:
                    std::cerr << "Client error. FD: " << event.client_fd
                              << " | " << event.error << '\n';
                    break;
                }
            }
        }

        server.stop();
    }
    catch (const std::exception &error)
    {
        std::cerr << "Server error: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
