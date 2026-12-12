
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>

#include <charconv>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{
    class TCPConnection
    {
    private:
        int socket_fd_{-1};
        std::string receive_buffer_;

    public:
        TCPConnection(const std::string &host, const std::string &port)
        {
            addrinfo hints{};
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_STREAM;

            addrinfo *addresses = nullptr;

            const int result = getaddrinfo(host.c_str(), port.c_str(), &hints, &addresses);

            if (result != 0)
                throw std::runtime_error(gai_strerror(result));

            for (addrinfo *address = addresses; address != nullptr; address = address->ai_next)
            {
                socket_fd_ = socket(address->ai_family, address->ai_socktype, address->ai_protocol);

                if (socket_fd_ == -1)
                    continue;

                if (connect(socket_fd_, address->ai_addr, address->ai_addrlen) == 0)
                    break;

                close(socket_fd_);
                socket_fd_ = -1;
            }

            freeaddrinfo(addresses);

            if (socket_fd_ == -1)
                throw std::runtime_error("Could not connect to exchange server");
        }

        ~TCPConnection()
        {
            if (socket_fd_ != -1)
                close(socket_fd_);
        }

        TCPConnection(const TCPConnection &) = delete;
        TCPConnection &operator=(const TCPConnection &) = delete;

        void send_message(const std::string &message)
        {
            std::size_t sent = 0;

            while (sent < message.size())
            {
                const ssize_t count = send(
                    socket_fd_,
                    message.data() + sent,
                    message.size() - sent,
                    MSG_NOSIGNAL);

                if (count < 0)
                {
                    if (errno == EINTR)
                        continue;

                    throw std::runtime_error("Failed to send message");
                }

                if (count == 0)
                    throw std::runtime_error("Connection closed while sending");

                sent += static_cast<std::size_t>(count);
            }
        }

        std::string receive_line()
        {
            while (true)
            {
                const std::size_t position = receive_buffer_.find('\n');

                if (position != std::string::npos)
                {
                    std::string line = receive_buffer_.substr(0, position);
                    receive_buffer_.erase(0, position + 1);

                    if (!line.empty() && line.back() == '\r')
                        line.pop_back();

                    return line;
                }

                if (receive_buffer_.size() > 4096)
                    throw std::runtime_error("Received message exceeds 4096 bytes");

                char buffer[1024];

                const ssize_t count = recv(socket_fd_, buffer, sizeof(buffer), 0);

                if (count < 0)
                {
                    if (errno == EINTR)
                        continue;

                    throw std::runtime_error("Failed to receive message");
                }

                if (count == 0)
                    throw std::runtime_error("Server closed the connection");

                receive_buffer_.append(buffer, static_cast<std::size_t>(count));
            }
        }
    };

    std::uint64_t parse_id(const std::string &value, const std::string &name)
    {
        std::uint64_t result{};

        const auto [ptr, error] = std::from_chars(
            value.data(),
            value.data() + value.size(),
            result);

        if (error != std::errc{} || ptr != value.data() + value.size() || result == 0)
            throw std::invalid_argument("Invalid " + name);

        return result;
    }

    void validate_welcome(const std::string &message)
    {
        constexpr std::string_view prefix = "WELCOME,";

        if (message.compare(0, prefix.size(), prefix) != 0)
            throw std::runtime_error("Invalid welcome message: " + message);

        const std::string client_id = message.substr(prefix.size());
        parse_id(client_id, "client ID");

        std::cout << "Connected. Client ID: " << client_id << "\n\n";
    }
}

int main(int argc, char *argv[])
{
    try
    {
        const std::string host = argc > 1 ? argv[1] : "127.0.0.1";
        const std::string port = argc > 2 ? argv[2] : "9000";

        const std::uint64_t order_id =
            argc > 3 ? parse_id(argv[3], "order ID") : 1001;

        const std::uint64_t request_id =
            argc > 4 ? parse_id(argv[4], "request ID") : 1;

        const std::string side = argc > 5 ? argv[5] : "BUY";
        const std::string price = argc > 6 ? argv[6] : "10000";
        const std::string quantity = argc > 7 ? argv[7] : "5";

        if (side != "BUY" && side != "SELL")
            throw std::invalid_argument("Side must be BUY or SELL");

        const std::uint64_t limit_price = parse_id(price, "limit price");
        const std::uint64_t order_quantity = parse_id(quantity, "quantity");

        std::cout << "====================================\n";
        std::cout << "     Exchange Workload Generator\n";
        std::cout << "====================================\n";

        TCPConnection connection(host, port);

        validate_welcome(connection.receive_line());

        const std::string request =
            "NEW," + std::to_string(order_id) + "," +
            std::to_string(request_id) + "," +
            side + ",LIMIT," + std::to_string(limit_price) + "," +
            std::to_string(order_quantity) + "\n";

        std::cout << "Submitting order:\n";
        std::cout << request;

        connection.send_message(request);

        std::cout << "\nServer response:\n";

        const std::string expected_done = "DONE," + std::to_string(request_id);

        while (true)
        {
            const std::string message = connection.receive_line();

            std::cout << message << '\n';

            if (message == expected_done)
                break;
        }

        std::cout << "\nWorkload completed successfully.\n";
    }
    catch (const std::exception &error)
    {
        std::cerr << "Workload generator error: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
