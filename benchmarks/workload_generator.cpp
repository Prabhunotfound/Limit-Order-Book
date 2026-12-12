
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cmath>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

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

    std::vector<std::string_view> split_fields(std::string_view message)
    {
        std::vector<std::string_view> fields;

        while (true)
        {
            const std::size_t position = message.find(',');

            if (position == std::string_view::npos)
            {
                fields.push_back(message);
                break;
            }

            fields.push_back(message.substr(0, position));
            message.remove_prefix(position + 1);
        }

        return fields;
    }

    void validate_welcome(const std::string &message)
    {
        constexpr std::string_view prefix = "WELCOME,";

        if (message.compare(0, prefix.size(), prefix) != 0)
            throw std::runtime_error("Invalid welcome message: " + message);

        parse_id(message.substr(prefix.size()), "client ID");
    }

    struct Statistics
    {
        std::atomic<std::uint64_t> accepted{0};
        std::atomic<std::uint64_t> rejected{0};
        std::atomic<std::uint64_t> unclassified{0};
        std::atomic<std::uint64_t> completed{0};
    };

    void run_client(
        TCPConnection &connection,
        std::uint64_t client_index,
        std::uint64_t orders_per_client,
        std::uint64_t start_order_id,
        const std::string &side,
        std::uint64_t price,
        std::uint64_t quantity,
        Statistics &statistics,
        std::vector<double> &latencies,
        std::string &error_message)
    {
        try
        {
            const std::uint64_t client_order_offset = client_index * orders_per_client;

            latencies.reserve(static_cast<std::size_t>(orders_per_client));

            for (std::uint64_t i = 0; i < orders_per_client; ++i)
            {
                const std::uint64_t order_id = start_order_id + client_order_offset + i;
                const std::uint64_t request_id = i + 1;

                const std::string request =
                    "NEW," + std::to_string(order_id) + "," +
                    std::to_string(request_id) + "," +
                    side + ",LIMIT," + std::to_string(price) + "," +
                    std::to_string(quantity) + "\n";

                const std::string expected_done = "DONE," + std::to_string(request_id);

                const auto request_start = std::chrono::steady_clock::now();

                connection.send_message(request);

                bool accepted = false;
                bool rejected = false;

                while (true)
                {
                    const std::string message = connection.receive_line();

                    if (message.compare(0, 7, "REPORT,") == 0)
                    {
                        const auto fields = split_fields(message);

                        if (fields.size() == 13 &&
                            fields[3] == std::to_string(request_id))
                        {
                            if (fields[4] == "ACCEPTED")
                                accepted = true;
                            else if (fields[4] == "REJECTED")
                                rejected = true;
                        }
                    }

                    if (message == expected_done)
                        break;
                }

                const auto request_end = std::chrono::steady_clock::now();

                const double latency_us =
                    std::chrono::duration<double, std::micro>(
                        request_end - request_start)
                        .count();

                latencies.push_back(latency_us);

                if (rejected)
                    ++statistics.rejected;
                else if (accepted)
                    ++statistics.accepted;
                else
                    ++statistics.unclassified;

                ++statistics.completed;
            }
        }
        catch (const std::exception &error)
        {
            error_message = error.what();
        }
    }
    double percentile(const std::vector<double> &sorted_latencies, double percentile_value)
    {
        if (sorted_latencies.empty())
            return 0.0;

        const double sample_count = static_cast<double>(sorted_latencies.size());

        const std::size_t index = static_cast<std::size_t>(
                                      std::ceil(percentile_value * sample_count)) -
                                  1;

        return sorted_latencies[index];
    }
}

int main(int argc, char *argv[])
{
    try
    {
        if (argc > 9)
        {
            throw std::invalid_argument(
                "Usage: workload_generator [host] [port] [clients] "
                "[orders_per_client] [start_order_id] [side] [price] [quantity]");
        }

        const std::string host = argc > 1 ? argv[1] : "127.0.0.1";
        const std::string port = argc > 2 ? argv[2] : "9000";

        const std::uint64_t client_count =
            argc > 3 ? parse_id(argv[3], "client count") : 2;

        const std::uint64_t orders_per_client =
            argc > 4 ? parse_id(argv[4], "orders per client") : 100;

        const std::uint64_t start_order_id =
            argc > 5 ? parse_id(argv[5], "starting order ID") : 1001;

        const std::string side = argc > 6 ? argv[6] : "BUY";

        const std::uint64_t price =
            argc > 7 ? parse_id(argv[7], "price") : 10000;

        const std::uint64_t quantity =
            argc > 8 ? parse_id(argv[8], "quantity") : 5;

        if (side != "BUY" && side != "SELL")
            throw std::invalid_argument("Side must be BUY or SELL");

        if (client_count > 256)
            throw std::invalid_argument("Maximum supported client count is 256");

        if (orders_per_client >
            (std::numeric_limits<std::uint64_t>::max() - start_order_id + 1) /
                client_count)
        {
            throw std::invalid_argument("Order ID range overflows");
        }

        const std::uint64_t total_orders = client_count * orders_per_client;

        std::cout << "====================================\n";
        std::cout << "  Concurrent Workload Generator\n";
        std::cout << "====================================\n";
        std::cout << "Host:             " << host << '\n';
        std::cout << "Port:             " << port << '\n';
        std::cout << "Clients:          " << client_count << '\n';
        std::cout << "Orders per client:" << orders_per_client << '\n';
        std::cout << "Total orders:     " << total_orders << '\n';
        std::cout << "Side:             " << side << '\n';
        std::cout << "Price:            " << price << '\n';
        std::cout << "Quantity:         " << quantity << "\n\n";

        std::vector<std::unique_ptr<TCPConnection>> connections;
        connections.reserve(static_cast<std::size_t>(client_count));

        std::cout << "Connecting clients...\n";

        for (std::uint64_t i = 0; i < client_count; ++i)
        {
            auto connection = std::make_unique<TCPConnection>(host, port);
            validate_welcome(connection->receive_line());

            connections.push_back(std::move(connection));
            std::cout << "Client " << (i + 1) << " connected.\n";
        }

        Statistics statistics;
        std::vector<std::string> errors(static_cast<std::size_t>(client_count));
        std::vector<std::vector<double>> client_latencies(
            static_cast<std::size_t>(client_count));

        std::vector<std::thread> workers;
        workers.reserve(static_cast<std::size_t>(client_count));

        const auto start_time = std::chrono::steady_clock::now();

        try
        {
            for (std::uint64_t i = 0; i < client_count; ++i)
            {
                const std::size_t index = static_cast<std::size_t>(i);

                workers.emplace_back(
                    run_client,
                    std::ref(*connections[index]),
                    i,
                    orders_per_client,
                    start_order_id,
                    std::cref(side),
                    price,
                    quantity,
                    std::ref(statistics),
                    std::ref(client_latencies[index]),
                    std::ref(errors[index]));
            }
        }
        catch (...)
        {
            for (auto &worker : workers)
            {
                if (worker.joinable())
                    worker.join();
            }

            throw;
        }

        for (auto &worker : workers)
            worker.join();

        const auto end_time = std::chrono::steady_clock::now();

        const double elapsed_seconds =
            std::chrono::duration<double>(end_time - start_time).count();

        const std::uint64_t accepted = statistics.accepted.load();
        const std::uint64_t rejected = statistics.rejected.load();
        const std::uint64_t unclassified = statistics.unclassified.load();
        const std::uint64_t completed = statistics.completed.load();

        const double throughput =
            elapsed_seconds > 0.0
                ? static_cast<double>(completed) / elapsed_seconds
                : 0.0;

        std::vector<double> all_latencies;

        for (const auto &latencies : client_latencies)
        {
            all_latencies.insert(
                all_latencies.end(),
                latencies.begin(),
                latencies.end());
        }

        std::sort(all_latencies.begin(), all_latencies.end());

        double average_latency = 0.0;

        for (const double latency : all_latencies)
            average_latency += latency;

        if (!all_latencies.empty())
            average_latency /= static_cast<double>(all_latencies.size());

        const double min_latency =
            all_latencies.empty() ? 0.0 : all_latencies.front();

        const double max_latency =
            all_latencies.empty() ? 0.0 : all_latencies.back();

        const double p50 = percentile(all_latencies, 0.50);
        const double p95 = percentile(all_latencies, 0.95);
        const double p99 = percentile(all_latencies, 0.99);

        std::cout << "\n====================================\n";
        std::cout << "       Concurrent Workload Summary\n";
        std::cout << "====================================\n";
        std::cout << "Clients:       " << client_count << '\n';
        std::cout << "Submitted:     " << total_orders << '\n';
        std::cout << "Completed:     " << completed << '\n';
        std::cout << "Accepted:      " << accepted << '\n';
        std::cout << "Rejected:      " << rejected << '\n';
        std::cout << "Unclassified:  " << unclassified << '\n';

        std::uint64_t failed_clients = 0;

        for (std::size_t i = 0; i < errors.size(); ++i)
        {
            if (!errors[i].empty())
            {
                ++failed_clients;
                std::cerr << "\n  Client " << (i + 1) << ": " << errors[i];
            }
        }

        std::cout << "Failed clients: " << failed_clients << '\n';
        std::cout << "Elapsed:       " << elapsed_seconds << " seconds\n";
        std::cout << "Throughput:    " << throughput << " requests/second\n";

        std::cout << "\n       Request Latency (microseconds)\n";
        std::cout << "------------------------------------\n";
        std::cout << std::fixed << std::setprecision(2);
        std::cout << "Samples:       " << all_latencies.size() << '\n';
        std::cout << "Average:       " << average_latency << " us\n";
        std::cout << "Minimum:       " << min_latency << " us\n";
        std::cout << "Median (p50):  " << p50 << " us\n";
        std::cout << "p95:           " << p95 << " us\n";
        std::cout << "p99:           " << p99 << " us\n";
        std::cout << "Maximum:       " << max_latency << " us\n";
        std::cout << "====================================\n";

        if (completed != total_orders || failed_clients != 0 ||
            rejected != 0 || unclassified != 0)
        {
            return 1;
        }
    }
    catch (const std::exception &error)
    {
        std::cerr << "Workload generator error: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
