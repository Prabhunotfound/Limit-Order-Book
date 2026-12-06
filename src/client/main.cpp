
#include "client/response.h"
#include "config.h"
#include "types.h"

#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <cerrno>
#include <deque>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
    class TCPConnection
    {
    private:
        int socket_fd_{-1};
        std::string receive_buffer_;
        std::deque<std::string> incoming_lines_;

        void extract_lines(std::size_t max_message_size)
        {
            while (true)
            {
                const std::size_t position = receive_buffer_.find('\n');

                if (position == std::string::npos)
                    break;

                if (position > max_message_size)
                    throw std::runtime_error("Server message too large");

                std::string line = receive_buffer_.substr(0, position);
                receive_buffer_.erase(0, position + 1);

                if (!line.empty() && line.back() == '\r')
                    line.pop_back();

                incoming_lines_.push_back(std::move(line));
            }

            if (receive_buffer_.size() > max_message_size)
                throw std::runtime_error("Server message too large");
        }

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
                throw std::system_error(errno, std::generic_category(), "socket");

            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_port = htons(port);

            if (inet_pton(AF_INET, host.c_str(), &address.sin_addr) != 1)
            {
                close();
                throw std::invalid_argument("Invalid IPv4 server address: " + host);
            }

            if (connect(
                    socket_fd_,
                    reinterpret_cast<sockaddr *>(&address),
                    sizeof(address)) == -1)
            {
                const int error = errno;
                close();
                throw std::system_error(error, std::generic_category(), "connect");
            }
        }

        int fd() const noexcept
        {
            return socket_fd_;
        }

        void send_message(const std::string &message)
        {
            std::size_t total_sent = 0;

            while (total_sent < message.size())
            {
                const ssize_t sent = send(
                    socket_fd_,
                    message.data() + total_sent,
                    message.size() - total_sent,
                    MSG_NOSIGNAL);

                if (sent > 0)
                {
                    total_sent += static_cast<std::size_t>(sent);
                    continue;
                }

                if (sent == -1 && errno == EINTR)
                    continue;

                if (sent == 0)
                    throw std::runtime_error("Socket closed during send");

                throw std::system_error(errno, std::generic_category(), "send");
            }
        }

        void receive_available(std::size_t max_message_size)
        {
            std::array<char, 4096> buffer{};

            const ssize_t received = recv(
                socket_fd_,
                buffer.data(),
                buffer.size(),
                0);

            if (received == 0)
                throw std::runtime_error("Server closed the connection");

            if (received == -1)
            {
                if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                    return;

                throw std::system_error(errno, std::generic_category(), "recv");
            }

            receive_buffer_.append(
                buffer.data(),
                static_cast<std::size_t>(received));

            extract_lines(max_message_size);
        }

        std::optional<std::string> pop_line()
        {
            if (incoming_lines_.empty())
                return std::nullopt;

            std::string line = std::move(incoming_lines_.front());
            incoming_lines_.pop_front();

            return line;
        }

        std::string receive_line(std::size_t max_message_size)
        {
            while (incoming_lines_.empty())
            {
                receive_available(max_message_size);
            }

            return *pop_line();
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
        SessionIdGenerator &ids,
        const std::string &side,
        exchange::Price price,
        exchange::Quantity quantity)
    {
        const exchange::OrderId order_id = ids.next_order_id();
        const exchange::ClientRequestId request_id = ids.next_request_id();

        return "NEW," +
               std::to_string(order_id) + "," +
               std::to_string(request_id) + "," +
               side + ",LIMIT," +
               std::to_string(price) + "," +
               std::to_string(quantity) + "\n";
    }

    std::string create_market_order_request(
        SessionIdGenerator &ids,
        const std::string &side,
        exchange::Quantity quantity)
    {
        const exchange::OrderId order_id = ids.next_order_id();
        const exchange::ClientRequestId request_id = ids.next_request_id();

        return "NEW," +
               std::to_string(order_id) + "," +
               std::to_string(request_id) + "," +
               side + ",MARKET,-," +
               std::to_string(quantity) + "\n";
    }

    std::string create_cancel_request(
        SessionIdGenerator &ids,
        exchange::OrderId order_id)
    {
        const exchange::ClientRequestId request_id = ids.next_request_id();

        return "CANCEL," +
               std::to_string(order_id) + "," +
               std::to_string(request_id) + "\n";
    }

    std::string create_modify_request(
        SessionIdGenerator &ids,
        exchange::OrderId order_id,
        exchange::Price new_price,
        exchange::Quantity new_total_quantity)
    {
        const exchange::ClientRequestId request_id = ids.next_request_id();

        return "MODIFY," +
               std::to_string(order_id) + "," +
               std::to_string(request_id) + "," +
               std::to_string(new_price) + "," +
               std::to_string(new_total_quantity) + "\n";
    }

    exchange::ClientId parse_welcome(const std::string &message)
    {
        constexpr const char prefix[] = "WELCOME,";

        if (message.compare(0, sizeof(prefix) - 1, prefix) != 0)
            throw std::runtime_error("Invalid welcome message: " + message);

        const char *first = message.data() + sizeof(prefix) - 1;
        const char *last = message.data() + message.size();

        exchange::ClientId client_id{};

        const auto [end, error] = std::from_chars(first, last, client_id);

        if (error != std::errc{} || end != last || client_id == 0)
            throw std::runtime_error("Invalid client ID in welcome message");

        return client_id;
    }

    std::string read_input(const std::string &prompt)
    {
        std::cout << prompt << std::flush;

        std::string input;

        if (!std::getline(std::cin, input))
            throw std::runtime_error("Terminal input closed");

        return input;
    }

    void display_notifications(std::deque<std::string> &notifications)
    {
        while (!notifications.empty())
        {
            const std::string message = std::move(notifications.front());
            notifications.pop_front();

            if (message.rfind("ERROR,", 0) == 0)
            {
                std::cout << "\n[SERVER ERROR] " << message.substr(6) << '\n';
                continue;
            }

            client::display_server_message(
                client::parse_server_message(message));
        }
    }

    void collect_notifications(
        TCPConnection &connection,
        std::size_t max_message_size,
        std::deque<std::string> &notifications)
    {
        while (true)
        {
            pollfd descriptor{};
            descriptor.fd = connection.fd();
            descriptor.events = POLLIN;

            const int result = poll(&descriptor, 1, 0);

            if (result == -1)
            {
                if (errno == EINTR)
                    continue;

                throw std::system_error(errno, std::generic_category(), "poll");
            }

            if (result == 0)
                break;

            if (descriptor.revents & (POLLERR | POLLNVAL))
                throw std::runtime_error("Server connection error");

            if (descriptor.revents & POLLIN)
            {
                connection.receive_available(max_message_size);

                while (auto message = connection.pop_line())
                    notifications.push_back(std::move(*message));

                continue;
            }

            if (descriptor.revents & POLLHUP)
                throw std::runtime_error("Server closed the connection");

            break;
        }
    }

    void wait_for_request(
        TCPConnection &connection,
        exchange::ClientId client_id,
        exchange::ClientRequestId request_id,
        std::size_t max_message_size,
        std::deque<std::string> &notifications)
    {
        const std::string done_marker = "DONE," + std::to_string(request_id);

        while (true)
        {
            auto message = connection.pop_line();

            if (!message)
            {
                pollfd descriptor{};
                descriptor.fd = connection.fd();
                descriptor.events = POLLIN;

                const int result = poll(&descriptor, 1, -1);

                if (result == -1)
                {
                    if (errno == EINTR)
                        continue;

                    throw std::system_error(errno, std::generic_category(), "poll");
                }

                if (descriptor.revents & (POLLIN | POLLHUP))
                    connection.receive_available(max_message_size);

                if (descriptor.revents & (POLLERR | POLLNVAL))
                    throw std::runtime_error("Server connection error");

                continue;
            }

            if (*message == done_marker)
                break;

            if (message->rfind("DONE,", 0) == 0)
                throw std::runtime_error("Received an unexpected DONE marker");

            if (message->rfind("ERROR,", 0) == 0)
                throw std::runtime_error("Server error: " + message->substr(6));

            const auto parsed = client::parse_server_message(*message);

            if (const auto *report = std::get_if<client::OrderReport>(&parsed))
            {
                if (report->client_id == client_id &&
                    report->request_id == request_id)
                {
                    client::display_server_message(parsed);
                }
                else
                {
                    notifications.push_back(std::move(*message));
                }
            }
            else
            {
                // Trade records sent before DONE belong to this request.
                client::display_server_message(parsed);
            }
        }

        // Preserve messages received in the same TCP read after DONE.
        while (auto message = connection.pop_line())
            notifications.push_back(std::move(*message));
    }

    std::int64_t parse_positive_integer(
        const std::string &input,
        const std::string &field_name)
    {
        std::int64_t value{};

        const auto [end, error] = std::from_chars(
            input.data(),
            input.data() + input.size(),
            value);

        if (error != std::errc{} ||
            end != input.data() + input.size() ||
            value <= 0)
        {
            throw std::invalid_argument(
                field_name + " must be a positive integer");
        }

        return value;
    }

    std::uint64_t parse_positive_unsigned(
        const std::string &input,
        const std::string &field_name)
    {
        std::uint64_t value{};

        const auto [end, error] = std::from_chars(
            input.data(),
            input.data() + input.size(),
            value);

        if (error != std::errc{} ||
            end != input.data() + input.size() ||
            value == 0)
        {
            throw std::invalid_argument(
                field_name + " must be a positive integer");
        }

        return value;
    }

    std::string read_side()
    {
        std::string side = read_input("\nSide (BUY/SELL): ");

        std::transform(
            side.begin(),
            side.end(),
            side.begin(),
            [](unsigned char character)
            {
                return static_cast<char>(std::toupper(character));
            });

        if (side != "BUY" && side != "SELL")
            throw std::invalid_argument("Side must be BUY or SELL");

        return side;
    }

    void place_limit_order(
        TCPConnection &connection,
        SessionIdGenerator &ids,
        exchange::ClientId client_id,
        std::size_t max_message_size,
        std::deque<std::string> &notifications)
    {
        const std::string side = read_side();

        const std::int64_t price =
            parse_positive_integer(read_input("Price: "), "Price");

        const exchange::Quantity quantity =
            parse_positive_unsigned(read_input("Quantity: "), "Quantity");

        const exchange::ClientRequestId request_id =
            ids.peek_next_request_id();

        const std::string request = create_limit_order_request(
            ids,
            side,
            static_cast<exchange::Price>(price),
            quantity);

        std::cout << "\nSubmitting limit order...\n";

        connection.send_message(request);

        wait_for_request(
            connection,
            client_id,
            request_id,
            max_message_size,
            notifications);
    }

    void place_market_order(
        TCPConnection &connection,
        SessionIdGenerator &ids,
        exchange::ClientId client_id,
        std::size_t max_message_size,
        std::deque<std::string> &notifications)
    {
        const std::string side = read_side();
        const exchange::Quantity quantity =
            parse_positive_unsigned(read_input("Quantity: "), "Quantity");

        const exchange::ClientRequestId request_id =
            ids.peek_next_request_id();

        const std::string request = create_market_order_request(
            ids,
            side,
            quantity);

        std::cout << "\nSubmitting market order...\n";
        connection.send_message(request);

        wait_for_request(
            connection,
            client_id,
            request_id,
            max_message_size,
            notifications);
    }

    void modify_order(
        TCPConnection &connection,
        SessionIdGenerator &ids,
        exchange::ClientId client_id,
        std::size_t max_message_size,
        std::deque<std::string> &notifications)
    {
        const exchange::OrderId order_id = parse_positive_unsigned(
            read_input("\nOrder ID: "),
            "Order ID");
        const exchange::Price new_price = parse_positive_integer(
            read_input("New price: "),
            "New price");
        const exchange::Quantity new_total_quantity = parse_positive_unsigned(
            read_input("New total quantity: "),
            "New total quantity");

        const exchange::ClientRequestId request_id =
            ids.peek_next_request_id();
        const std::string request = create_modify_request(
            ids,
            order_id,
            new_price,
            new_total_quantity);

        std::cout << "\nSubmitting modification...\n";
        connection.send_message(request);

        wait_for_request(
            connection,
            client_id,
            request_id,
            max_message_size,
            notifications);
    }

    void cancel_order(
        TCPConnection &connection,
        SessionIdGenerator &ids,
        exchange::ClientId client_id,
        std::size_t max_message_size,
        std::deque<std::string> &notifications)
    {
        const exchange::OrderId order_id = parse_positive_unsigned(
            read_input("\nOrder ID: "),
            "Order ID");

        const exchange::ClientRequestId request_id =
            ids.peek_next_request_id();
        const std::string request = create_cancel_request(ids, order_id);

        std::cout << "\nSubmitting cancellation...\n";
        connection.send_message(request);

        wait_for_request(
            connection,
            client_id,
            request_id,
            max_message_size,
            notifications);
    }

    void display_session_information(
        exchange::ClientId client_id,
        const SessionIdGenerator &ids)
    {
        std::cout << "\nSESSION INFORMATION\n";
        std::cout << "-------------------\n";
        std::cout << "Client ID      : " << client_id << '\n';
        std::cout << "Next Order ID  : " << ids.peek_next_order_id() << '\n';
        std::cout << "Next Request ID: " << ids.peek_next_request_id() << '\n';
    }
}

int main()
{
    try
    {
        const exchange::ExchangeConfig config =
            exchange::load_config("config/exchange.conf");

        std::cout << "========================================\n";
        std::cout << "       MINI ELECTRONIC EXCHANGE\n";
        std::cout << "========================================\n\n";

        std::cout << "Connecting to exchange at "
                  << config.network.host << ':'
                  << config.network.port << "...\n\n";

        TCPConnection connection;
        connection.connect_to(config.network.host, config.network.port);

        const std::string welcome =
            connection.receive_line(config.network.max_message_size);

        const exchange::ClientId client_id = parse_welcome(welcome);
        SessionIdGenerator ids(client_id);

        std::cout << "Connected successfully.\n";
        std::cout << "Server assigned Client ID: " << client_id << '\n';

        std::deque<std::string> notifications;

        bool connected = true;

        while (connected)
        {
            std::cout << "\n";
            std::cout << "========== TRADING MENU ==========\n";
            std::cout << "1. Place Limit Order\n";
            std::cout << "2. Place Market Order\n";
            std::cout << "3. Modify Existing Order\n";
            std::cout << "4. Cancel Existing Order\n";
            std::cout << "5. View Session Information\n";
            std::cout << "6. View Notifications\n";
            std::cout << "7. Disconnect\n";
            std::cout << "==================================\n";

            const std::string choice = read_input("Select an option: ");

            try
            {
                if (choice == "1")
                {
                    place_limit_order(
                        connection,
                        ids,
                        client_id,
                        config.network.max_message_size,
                        notifications);
                }
                else if (choice == "2")
                {
                    place_market_order(
                        connection,
                        ids,
                        client_id,
                        config.network.max_message_size,
                        notifications);
                }
                else if (choice == "3")
                {
                    modify_order(
                        connection,
                        ids,
                        client_id,
                        config.network.max_message_size,
                        notifications);
                }
                else if (choice == "4")
                {
                    cancel_order(
                        connection,
                        ids,
                        client_id,
                        config.network.max_message_size,
                        notifications);
                }
                else if (choice == "5")
                {
                    display_session_information(client_id, ids);
                }
                else if (choice == "6")
                {
                    collect_notifications(
                        connection,
                        config.network.max_message_size,
                        notifications);

                    if (notifications.empty())
                    {
                        std::cout << "\nNo new notifications.\n";
                    }
                    else
                    {
                        std::cout << "\n========== NOTIFICATIONS ==========\n";
                        display_notifications(notifications);
                        std::cout << "===================================\n";
                    }
                }
                else if (choice == "7")
                {
                    connected = false;
                }
                else
                {
                    std::cout << "\nInvalid menu option. Try again.\n";
                }
            }
            catch (const std::exception &error)
            {
                std::cout << "\nOperation failed: " << error.what() << '\n';
            }
        }

        std::cout << "\nDisconnecting from exchange...\n";
        connection.close();

        std::cout << "Disconnected.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "\nTrading client error: " << error.what() << '\n';
        return 1;
    }
}
