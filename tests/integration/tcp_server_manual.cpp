
#include "network/tcp_server.h"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

int main()
{
    constexpr std::uint16_t PORT = 19001;

    try
    {
        network::TCPServer server("127.0.0.1", PORT);

        server.start();

        std::cout << "TCP server listening on 127.0.0.1:" << PORT << '\n';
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
                    std::cout << "Received from FD " << event.client_fd
                              << ": " << event.data << '\n';

                    server.send_message(event.client_fd, "ACK: " + event.data);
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
