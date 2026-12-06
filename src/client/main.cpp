#include "client/response.h"
#include "config.h"
#include "types.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cstdint>
#include <limits>
#include <array>
#include <charconv>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace
{
    class TCPConnection
    {
    private:
        int socket_fd_{-1};
        std::string receive_buffer_;

    public:
        TCPConnection() = default;

        ~TCPConnection()
        {
            close();
        }

        TCPConnection(const TCPConnection &) = delete;
        TCPConnection &operator=(const TCPConnection &) = delete;

        void connect_to(const std::string &host, std::uint16_t port)
        {
            socket_fd_ = socket(AF_INET, SOCK_STREAM, 0);

            if (socket_fd_ == -1)
                throw std::system_error(
                    errno, std::generic_category(), "socket");

            sockaddr_in server_address{};
            server_address.sin_family = AF_INET;
            server_address.sin_port = htons(port);

            const int result = inet_pton(
                AF_INET,
                host.c_str(),
                &server_address.sin_addr);

            if (result != 1)
            {
                close();
                throw std::invalid_argument(
                    "Invalid IPv4 server address: " + host);
            }

            if (connect(
                    socket_fd_,
                    reinterpret_cast<sockaddr *>(&server_address),
                    sizeof(server_address)) == -1)
            {
                const int error = errno;
                close();

                throw std::system_error(
                    error, std::generic_category(), "connect");
            }
        }

        std::string receive_line(std::size_t max_message_size)
        {
            while (true)
            {
                const std::size_t newline_position =
                    receive_buffer_.find('\n');

                if (newline_position != std::string::npos)
                {
                    if (newline_position > max_message_size)
                        throw std::runtime_error("Server message too large");

                    std::string line =
                        receive_buffer_.substr(0, newline_position);

                    receive_buffer_.erase(0, newline_position + 1);

                    if (!line.empty() && line.back() == '\r')
                        line.pop_back();

                    return line;
                }

                if (receive_buffer_.size() > max_message_size)
                    throw std::runtime_error("Server message too large");

                std::array<char, 1024> buffer{};

                const ssize_t bytes_received = recv(
                    socket_fd_,
                    buffer.data(),
                    buffer.size(),
                    0);

                if (bytes_received > 0)
                {
                    receive_buffer_.append(
                        buffer.data(),
                        static_cast<std::size_t>(bytes_received));

                    continue;
                }

                if (bytes_received == 0)
                    throw std::runtime_error(
                        "Server closed the connection");

                if (errno == EINTR)
                    continue;

                throw std::system_error(
                    errno, std::generic_category(), "recv");
            }
        }

        void send_message(const std::string &message)
        {
            std::size_t total_sent = 0;

            while (total_sent < message.size())
            {
                const ssize_t bytes_sent = send(
                    socket_fd_,
                    message.data() + total_sent,
                    message.size() - total_sent,
                    MSG_NOSIGNAL);

                if (bytes_sent > 0)
                {
                    total_sent += static_cast<std::size_t>(bytes_sent);
                    continue;
                }

                if (bytes_sent == -1 && errno == EINTR)
                    continue;

                if (bytes_sent == 0)
                    throw std::runtime_error("Socket closed during send");

                throw std::system_error(
                    errno, std::generic_category(), "send");
            }
        }

        void close() noexcept
        {
            if (socket_fd_ != -1)
            {
                ::close(socket_fd_);
                socket_fd_ = -1;
            }
        }
    };

    class SessionIdGenerator
    {
    private:
        exchange::ClientId client_id_;
        std::uint32_t order_counter_{0};
        exchange::ClientRequestId request_counter_{0};

    public:
        explicit SessionIdGenerator(exchange::ClientId client_id)
            : client_id_(client_id)
        {
            if (client_id_ == 0 ||
                client_id_ > std::numeric_limits<std::uint32_t>::max())
            {
                throw std::invalid_argument("Client ID exceeds supported range");
            }
        }

        exchange::OrderId next_order_id()
        {
            if (order_counter_ == std::numeric_limits<std::uint32_t>::max())
                throw std::overflow_error("Order ID counter exhausted");

            ++order_counter_;

            return (static_cast<exchange::OrderId>(client_id_) << 32U) |
                   static_cast<exchange::OrderId>(order_counter_);
        }

        exchange::ClientRequestId next_request_id()
        {
            if (request_counter_ ==
                std::numeric_limits<exchange::ClientRequestId>::max())
            {
                throw std::overflow_error("Request ID counter exhausted");
            }

            return ++request_counter_;
        }

        exchange::OrderId peek_next_order_id() const
        {
            if (order_counter_ == std::numeric_limits<std::uint32_t>::max())
                throw std::overflow_error("Order ID counter exhausted");

            return (static_cast<exchange::OrderId>(client_id_) << 32U) |
                   static_cast<exchange::OrderId>(order_counter_ + 1);
        }

        exchange::ClientRequestId peek_next_request_id() const
        {
            if (request_counter_ ==
                std::numeric_limits<exchange::ClientRequestId>::max())
            {
                throw std::overflow_error("Request ID counter exhausted");
            }

            return request_counter_ + 1;
        }
    };

    std::string create_limit_order_request(
        SessionIdGenerator &id_generator,
        const std::string &side,
        exchange::Price price,
        exchange::Quantity quantity)
    {
        const exchange::OrderId order_id =
            id_generator.next_order_id();

        const exchange::ClientRequestId request_id =
            id_generator.next_request_id();

        return "NEW," +
               std::to_string(order_id) + "," +
               std::to_string(request_id) + "," +
               side + ",LIMIT," +
               std::to_string(price) + "," +
               std::to_string(quantity) + "\n";
    }

    exchange::ClientId parse_welcome(const std::string &message)
    {
        constexpr const char prefix[] = "WELCOME,";

        if (message.compare(0, sizeof(prefix) - 1, prefix) != 0)
            throw std::runtime_error(
                "Invalid welcome message from server: " + message);

        const char *first = message.data() + sizeof(prefix) - 1;
        const char *last = message.data() + message.size();

        exchange::ClientId client_id{};

        const auto [end, error] = std::from_chars(first, last, client_id);

        if (error != std::errc{} || end != last || client_id == 0)
            throw std::runtime_error(
                "Invalid client ID in welcome message");

        return client_id;
    }
}

int main()
{
    try
    {
        const exchange::ExchangeConfig config = exchange::load_config("config/exchange.conf");

        std::cout << "========================================\n";
        std::cout << "       MINI ELECTRONIC EXCHANGE\n";
        std::cout << "========================================\n\n";
        std::cout << "Connecting to exchange at " << config.network.host << ':' << config.network.port << "...\n\n";

        TCPConnection connection;

        connection.connect_to(config.network.host, config.network.port);

        std::cout << "TCP connection established.\n";

        const std::string welcome_message = connection.receive_line(config.network.max_message_size);

        const exchange::ClientId client_id = parse_welcome(welcome_message);
        SessionIdGenerator id_generator(client_id);
        std::cout << "\nConnected successfully.\n\n";
        std::cout << "Server assigned Client ID: " << client_id << '\n';
        std::cout << "Next Order ID: " << id_generator.peek_next_order_id() << '\n';
        std::cout << "Next Request ID: " << id_generator.peek_next_request_id() << '\n';

        std::cout << "\nTrading session initialized.\n";

        std::string side;
        std::int64_t price_input{};
        std::int64_t quantity_input{};

        std::cout << "\nPLACE LIMIT ORDER\n";
        std::cout << "-----------------\n";
        std::cout << "Side (BUY/SELL): ";
        std::cin >> side;
        std::cout << "Price: ";
        std::cin >> price_input;
        std::cout << "Quantity: ";
        std::cin >> quantity_input;

        if (!std::cin)
            throw std::runtime_error("Invalid order input");

        if (side != "BUY" && side != "SELL")
            throw std::invalid_argument("Side must be BUY or SELL");

        if (price_input <= 0 || quantity_input <= 0)
            throw std::invalid_argument("Price and quantity must be positive");

        const exchange::ClientRequestId request_id =
            id_generator.peek_next_request_id();

        const std::string request = create_limit_order_request(
            id_generator,
            side,
            static_cast<exchange::Price>(price_input),
            static_cast<exchange::Quantity>(quantity_input));

        std::cout << "\nSubmitting order...\n";
        connection.send_message(request);

        const std::string done_marker =
            "DONE," + std::to_string(request_id);

        while (true)
        {
            const std::string response =
                connection.receive_line(config.network.max_message_size);

            if (response == done_marker)
                break;

            client::display_server_message(
                client::parse_server_message(response));
        }
        std::cout << "\nPress Enter to disconnect...";

        std::string input;
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        std::getline(std::cin, input);

        std::cout << "\nDisconnecting from exchange...\n";

        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "\nTrading client error: " << error.what() << '\n';

        return 1;
    }
}
