#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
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
                    socket_fd_, message.data() + sent, message.size() - sent, MSG_NOSIGNAL);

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
            value.data(), value.data() + value.size(), result);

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

    enum class WorkloadMode
    {
        Resting,
        Matching,
        Mixed
    };

    enum class QuantityPattern
    {
        Fixed,
        Variable
    };

    struct Statistics
    {
        std::atomic<std::uint64_t> accepted{0};
        std::atomic<std::uint64_t> rejected{0};
        std::atomic<std::uint64_t> unclassified{0};
        std::atomic<std::uint64_t> completed{0};
        std::atomic<std::uint64_t> trades{0};
        std::atomic<std::uint64_t> executed_quantity{0};
    };

    std::uint64_t checked_add(std::uint64_t left, std::uint64_t right)
    {
        if (right > std::numeric_limits<std::uint64_t>::max() - left)
            throw std::invalid_argument("Expected executed quantity overflows");
        return left + right;
    }

    std::uint64_t checked_multiply(std::uint64_t left, std::uint64_t right)
    {
        if (left != 0 && right > std::numeric_limits<std::uint64_t>::max() / left)
            throw std::invalid_argument("Expected executed quantity overflows");
        return left * right;
    }

    std::uint64_t triangular_sum(std::uint64_t value)
    {
        if (value == std::numeric_limits<std::uint64_t>::max())
            throw std::invalid_argument("Maximum quantity is too large");

        std::uint64_t left = value;
        std::uint64_t right = value + 1;

        if (left % 2 == 0)
            left /= 2;
        else
            right /= 2;

        return checked_multiply(left, right);
    }

    // Sum of the repeating sequence 1, 2, ..., maximum_quantity over [start, start + count).
    std::uint64_t variable_quantity_prefix(std::uint64_t count, std::uint64_t maximum_quantity)
    {
        const std::uint64_t complete_cycles = count / maximum_quantity;
        const std::uint64_t remainder = count % maximum_quantity;
        return checked_add(
            checked_multiply(complete_cycles, triangular_sum(maximum_quantity)),
            triangular_sum(remainder));
    }

    std::uint64_t variable_quantity_range(
        std::uint64_t start,
        std::uint64_t count,
        std::uint64_t maximum_quantity)
    {
        return variable_quantity_prefix(checked_add(start, count), maximum_quantity) -
               variable_quantity_prefix(start, maximum_quantity);
    }

    std::uint64_t quantity_sum(
        std::uint64_t start,
        std::uint64_t count,
        QuantityPattern pattern,
        std::uint64_t quantity)
    {
        if (pattern == QuantityPattern::Fixed)
            return checked_multiply(count, quantity);
        return variable_quantity_range(start, count, quantity);
    }

    // Distribute a phase's total orders evenly over the connected clients.
    std::vector<std::uint64_t> distribute_orders(
        std::uint64_t total_orders,
        std::uint64_t client_count)
    {
        std::vector<std::uint64_t> counts(static_cast<std::size_t>(client_count));
        const std::uint64_t base = total_orders / client_count;
        const std::uint64_t remainder = total_orders % client_count;

        for (std::uint64_t i = 0; i < client_count; ++i)
            counts[static_cast<std::size_t>(i)] = base + (i < remainder ? 1 : 0);

        return counts;
    }

    void run_client(
        TCPConnection &connection,
        std::uint64_t order_count,
        std::uint64_t first_order_id,
        std::uint64_t first_request_id,
        std::uint64_t quantity_sequence_offset,
        const std::string &side,
        QuantityPattern quantity_pattern,
        std::uint64_t price,
        std::uint64_t quantity,
        Statistics &statistics,
        std::vector<double> &latencies,
        std::string &error_message)
    {
        try
        {
            latencies.reserve(latencies.size() + static_cast<std::size_t>(order_count));

            for (std::uint64_t i = 0; i < order_count; ++i)
            {
                const std::uint64_t order_id = first_order_id + i;
                const std::uint64_t request_id = first_request_id + i;
                const std::uint64_t sequence_index = quantity_sequence_offset + i;
                const std::uint64_t order_quantity =
                    quantity_pattern == QuantityPattern::Variable
                        ? (sequence_index % quantity) + 1
                        : quantity;

                const std::string request =
                    "NEW," + std::to_string(order_id) + "," +
                    std::to_string(request_id) + "," + side + ",LIMIT," +
                    std::to_string(price) + "," + std::to_string(order_quantity) + "\n";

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
                        if (fields.size() == 13 && fields[3] == std::to_string(request_id))
                        {
                            if (fields[4] == "ACCEPTED")
                                accepted = true;
                            else if (fields[4] == "REJECTED")
                                rejected = true;
                        }
                    }
                    else if (message.compare(0, 6, "TRADE,") == 0)
                    {
                        const auto fields = split_fields(message);
                        if (fields.size() != 8)
                            throw std::runtime_error("Malformed TRADE message: " + message);

                        std::uint64_t executed_quantity{};
                        const auto [ptr, error] = std::from_chars(
                            fields[6].data(), fields[6].data() + fields[6].size(),
                            executed_quantity);

                        if (error != std::errc{} ||
                            ptr != fields[6].data() + fields[6].size() ||
                            executed_quantity == 0)
                        {
                            throw std::runtime_error(
                                "Invalid executed quantity in TRADE message: " + message);
                        }

                        ++statistics.trades;
                        statistics.executed_quantity.fetch_add(executed_quantity);
                    }

                    if (message == expected_done)
                        break;
                }

                const auto request_end = std::chrono::steady_clock::now();
                latencies.push_back(
                    std::chrono::duration<double, std::micro>(request_end - request_start).count());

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
        if (argc > 12)
        {
            throw std::invalid_argument(
                "Usage: workload_generator [host] [port] [clients] "
                "[orders_per_client] [start_order_id] [side] [price] [quantity] "
                "[resting|matching|mixed] [fixed|variable] [resting_percentage]");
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
        const std::uint64_t price = argc > 7 ? parse_id(argv[7], "price") : 10000;
        const std::uint64_t quantity = argc > 8 ? parse_id(argv[8], "quantity") : 5;
        const std::string mode_argument = argc > 9 ? argv[9] : "resting";
        const std::string quantity_pattern_argument = argc > 10 ? argv[10] : "fixed";
        const std::uint64_t resting_percentage =
            argc > 11 ? parse_id(argv[11], "resting percentage") : 70;

        WorkloadMode mode;
        if (mode_argument == "resting")
            mode = WorkloadMode::Resting;
        else if (mode_argument == "matching")
            mode = WorkloadMode::Matching;
        else if (mode_argument == "mixed")
            mode = WorkloadMode::Mixed;
        else
            throw std::invalid_argument("Mode must be resting, matching, or mixed");

        QuantityPattern quantity_pattern;
        if (quantity_pattern_argument == "fixed")
            quantity_pattern = QuantityPattern::Fixed;
        else if (quantity_pattern_argument == "variable")
            quantity_pattern = QuantityPattern::Variable;
        else
            throw std::invalid_argument("Quantity pattern must be fixed or variable");

        if (side != "BUY" && side != "SELL")
            throw std::invalid_argument("Side must be BUY or SELL");
        if (client_count > 256)
            throw std::invalid_argument("Maximum supported client count is 256");
        if (mode == WorkloadMode::Matching && client_count % 2 != 0)
            throw std::invalid_argument("Matching mode requires an even number of clients");
        if (mode == WorkloadMode::Mixed && (resting_percentage == 0 || resting_percentage >= 100))
            throw std::invalid_argument("Mixed mode resting percentage must be between 1 and 99");
        if (orders_per_client >
            (std::numeric_limits<std::uint64_t>::max() - start_order_id + 1) / client_count)
            throw std::invalid_argument("Order ID range overflows");

        const std::uint64_t total_orders = checked_multiply(client_count, orders_per_client);
        const std::uint64_t resting_orders =
            mode == WorkloadMode::Mixed
                ? checked_multiply(total_orders, resting_percentage) / 100
                : 0;
        const std::uint64_t matching_orders =
            mode == WorkloadMode::Mixed ? total_orders - resting_orders : 0;

        if (mode == WorkloadMode::Mixed && (resting_orders == 0 || matching_orders == 0))
            throw std::invalid_argument("Mixed mode must contain both resting and matching orders");

        std::uint64_t expected_trades = 0;
        std::uint64_t expected_executed_quantity = 0;

        if (mode == WorkloadMode::Matching)
        {
            expected_trades = total_orders / 2;
            if (quantity_pattern == QuantityPattern::Fixed)
                expected_executed_quantity = checked_multiply(expected_trades, quantity);
            else
            {
                const std::uint64_t per_client_volume =
                    quantity_sum(0, orders_per_client, quantity_pattern, quantity);
                expected_executed_quantity =
                    checked_multiply(client_count / 2, per_client_volume);
            }
        }
        else if (mode == WorkloadMode::Mixed)
        {
            const std::uint64_t resting_volume =
                quantity_sum(0, resting_orders, quantity_pattern, quantity);
            const std::uint64_t matching_volume =
                quantity_sum(resting_orders, matching_orders, quantity_pattern, quantity);
            expected_executed_quantity = std::min(resting_volume, matching_volume);

            if (quantity_pattern == QuantityPattern::Fixed)
                expected_trades = std::min(resting_orders, matching_orders);
        }

        std::cout << "====================================\n";
        std::cout << "  Concurrent Workload Generator\n";
        std::cout << "====================================\n";
        std::cout << "Host:             " << host << '\n';
        std::cout << "Port:             " << port << '\n';
        std::cout << "Clients:          " << client_count << '\n';
        std::cout << "Orders per client:" << orders_per_client << '\n';
        std::cout << "Total orders:     " << total_orders << '\n';
        std::cout << "Mode:             " << mode_argument << '\n';
        std::cout << "Side:             " << side << '\n';
        std::cout << "Price:            " << price << '\n';
        std::cout << "Quantity pattern: " << quantity_pattern_argument << '\n';

        if (quantity_pattern == QuantityPattern::Fixed)
            std::cout << "Quantity:         " << quantity << '\n';
        else
            std::cout << "Quantity range:   1-" << quantity << '\n';

        if (mode == WorkloadMode::Mixed)
        {
            std::cout << "Resting orders:   " << resting_orders << " ("
                      << resting_percentage << "%)\n";
            std::cout << "Matching orders:  " << matching_orders << " ("
                      << (100 - resting_percentage) << "%)\n";
        }
        std::cout << '\n';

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

        const auto start_time = std::chrono::steady_clock::now();

        // Run one phase. Each client receives a contiguous, non-overlapping order-ID range.
        const auto run_phase = [&](const std::vector<std::uint64_t> &counts,
                                   std::uint64_t phase_order_offset,
                                   const std::string &phase_side,
                                   const std::vector<std::uint64_t> &request_starts,
                                   const std::vector<std::uint64_t> &quantity_offsets)
        {
            std::vector<std::thread> workers;
            workers.reserve(static_cast<std::size_t>(client_count));
            std::uint64_t order_prefix = 0;

            try
            {
                for (std::uint64_t i = 0; i < client_count; ++i)
                {
                    const std::size_t index = static_cast<std::size_t>(i);
                    const std::uint64_t count = counts[index];
                    const std::uint64_t first_order_id =
                        start_order_id + phase_order_offset + order_prefix;
                    order_prefix += count;

                    if (count == 0)
                        continue;

                    workers.emplace_back(
                        run_client,
                        std::ref(*connections[index]),
                        count,
                        first_order_id,
                        request_starts[index],
                        quantity_offsets[index],
                        std::cref(phase_side),
                        quantity_pattern,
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
                    if (worker.joinable())
                        worker.join();
                throw;
            }

            for (auto &worker : workers)
                worker.join();
        };

        if (mode == WorkloadMode::Mixed)
        {
            const std::vector<std::uint64_t> resting_counts =
                distribute_orders(resting_orders, client_count);
            const std::vector<std::uint64_t> matching_counts =
                distribute_orders(matching_orders, client_count);

            std::vector<std::uint64_t> resting_request_starts(
                static_cast<std::size_t>(client_count), 1);
            std::vector<std::uint64_t> matching_request_starts(
                static_cast<std::size_t>(client_count));
            std::vector<std::uint64_t> resting_quantity_offsets(
                static_cast<std::size_t>(client_count));
            std::vector<std::uint64_t> matching_quantity_offsets(
                static_cast<std::size_t>(client_count));

            std::uint64_t resting_prefix = 0;
            std::uint64_t matching_prefix = 0;

            for (std::uint64_t i = 0; i < client_count; ++i)
            {
                const std::size_t index = static_cast<std::size_t>(i);
                matching_request_starts[index] = resting_counts[index] + 1;
                resting_quantity_offsets[index] = resting_prefix;
                matching_quantity_offsets[index] = resting_orders + matching_prefix;
                resting_prefix += resting_counts[index];
                matching_prefix += matching_counts[index];
            }

            std::cout << "\nPhase 1: submitting resting liquidity...\n";
            run_phase(resting_counts, 0, side,
                      resting_request_starts, resting_quantity_offsets);

            std::cout << "Phase 2: submitting matching orders...\n";
            const std::string opposite_side = side == "BUY" ? "SELL" : "BUY";
            run_phase(matching_counts, resting_orders, opposite_side,
                      matching_request_starts, matching_quantity_offsets);
        }
        else
        {
            const std::vector<std::uint64_t> counts(
                static_cast<std::size_t>(client_count), orders_per_client);
            std::vector<std::uint64_t> request_starts(
                static_cast<std::size_t>(client_count), 1);
            std::vector<std::uint64_t> quantity_offsets(
                static_cast<std::size_t>(client_count), 0);

            if (mode == WorkloadMode::Resting)
            {
                run_phase(counts, 0, side, request_starts, quantity_offsets);
            }
            else
            {
                // Preserve the original matching mode's alternating client sides.
                // Run each client in its own worker with the side selected by client index.
                std::vector<std::thread> workers;
                workers.reserve(static_cast<std::size_t>(client_count));

                try
                {
                    for (std::uint64_t i = 0; i < client_count; ++i)
                    {
                        const std::size_t index = static_cast<std::size_t>(i);
                        const std::string client_side =
                            i % 2 == 0 ? side : (side == "BUY" ? "SELL" : "BUY");

                        workers.emplace_back(
                            run_client,
                            std::ref(*connections[index]),
                            orders_per_client,
                            start_order_id + i * orders_per_client,
                            1,
                            0,
                            std::cref(client_side),
                            quantity_pattern,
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
                        if (worker.joinable())
                            worker.join();
                    throw;
                }

                for (auto &worker : workers)
                    worker.join();
            }
        }

        const auto end_time = std::chrono::steady_clock::now();
        const double elapsed_seconds =
            std::chrono::duration<double>(end_time - start_time).count();

        const std::uint64_t accepted = statistics.accepted.load();
        const std::uint64_t rejected = statistics.rejected.load();
        const std::uint64_t unclassified = statistics.unclassified.load();
        const std::uint64_t completed = statistics.completed.load();
        const std::uint64_t trades = statistics.trades.load();
        const std::uint64_t executed_quantity = statistics.executed_quantity.load();
        const double throughput = elapsed_seconds > 0.0
                                      ? static_cast<double>(completed) / elapsed_seconds
                                      : 0.0;

        std::vector<double> all_latencies;
        for (const auto &latencies : client_latencies)
            all_latencies.insert(all_latencies.end(), latencies.begin(), latencies.end());
        std::sort(all_latencies.begin(), all_latencies.end());

        double average_latency = 0.0;
        for (const double latency : all_latencies)
            average_latency += latency;
        if (!all_latencies.empty())
            average_latency /= static_cast<double>(all_latencies.size());

        const double min_latency = all_latencies.empty() ? 0.0 : all_latencies.front();
        const double max_latency = all_latencies.empty() ? 0.0 : all_latencies.back();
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
        std::cout << "Trades:        " << trades << '\n';
        std::cout << "Executed qty:  " << executed_quantity << '\n';

        if (mode == WorkloadMode::Matching || mode == WorkloadMode::Mixed)
        {
            if (quantity_pattern == QuantityPattern::Fixed)
                std::cout << "Expected trades:       " << expected_trades << '\n';
            else
                std::cout << "Expected trades:       dynamic (depends on fill fragmentation)\n";
            std::cout << "Expected executed qty: " << expected_executed_quantity << '\n';
        }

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

        const bool trade_totals_mismatch =
            (mode == WorkloadMode::Matching || mode == WorkloadMode::Mixed) &&
            (executed_quantity != expected_executed_quantity ||
             (quantity_pattern == QuantityPattern::Fixed && trades != expected_trades));

        if (completed != total_orders || failed_clients != 0 || rejected != 0 ||
            unclassified != 0 || trade_totals_mismatch)
        {
            if (trade_totals_mismatch)
                std::cerr << "Trade statistics do not match the expected workload.\n";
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
