
#include "network/tcp_server.h"

#include <iostream>
#include <stdexcept>

int main()
{
    try
    {
        TCPServer server("127.0.0.1", 9000);

        server.start();

        std::cout << "TCP server listening on 127.0.0.1:9000\n";
        std::cout << "Waiting for a client...\n";

        server.accept_client();

        std::cout << "Client connected.\n";

        while (server.has_client())
        {
            std::string message = server.receive_message();

            if (message.empty())
            {
                std::cout << "Client disconnected.\n";
                break;
            }

            std::cout << "Received: " << message << '\n';

            server.send_message("ACK: " + message);
        }

        server.stop();
    }
    catch (const std::exception &e)
    {
        std::cerr << "Server error: " << e.what() << '\n';
        return 1;
    }

    return 0;
}