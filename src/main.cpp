
#include "config.h"
#include "logger.h"
#include "matching_engine.h"

#include "network/protocol.h"
#include "network/request_handler.h"
#include "network/tcp_server.h"

#include <algorithm>
#include <csignal>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace
{
    volatile std::sig_atomic_t running = 1;

    void handle_signal(int)
    {
        running = 0;
    }

    struct ClientSession
    {
        exchange::ClientId client_id;
        Protocol protocol;
        network::RequestHandler handler;

        ClientSession(
            exchange::MatchingEngine &engine,
            exchange::ClientId id,
            std::size_t max_message_size)
            : client_id(id),
              protocol(max_message_size),
              handler(engine, id)
        {
        }
    };

    const char *event_name(exchange::OrderEventType event)
    {
        using exchange::OrderEventType;

        switch (event)
        {
        case OrderEventType::Accepted:
            return "ACCEPTED";
        case OrderEventType::Rejected:
            return "REJECTED";
        case OrderEventType::PartiallyFilled:
            return "PARTIAL_FILL";
        case OrderEventType::Filled:
            return "FILLED";
        case OrderEventType::Cancelled:
            return "CANCELLED";
        case OrderEventType::Modified:
            return "MODIFIED";
        }

        return "UNKNOWN";
    }

    const char *status_name(
        const std::optional<exchange::OrderStatus> &status)
    {
        using exchange::OrderStatus;

        if (!status)
            return "-";

        switch (*status)
        {
        case OrderStatus::Open:
            return "OPEN";
        case OrderStatus::PartiallyFilled:
            return "PARTIALLY_FILLED";
        case OrderStatus::Filled:
            return "FILLED";
        case OrderStatus::Cancelled:
            return "CANCELLED";
        }

        return "UNKNOWN";
    }

    std::string clean_field(const std::string &value)
    {
        std::string result = value;

        for (char &character : result)
        {
            if (character == ',' || character == '\n' || character == '\r')
                character = ' ';
        }

        return result.empty() ? "-" : result;
    }

    std::string serialize_report(const exchange::ExecutionReport &report)
    {
        std::ostringstream output;

        output << "REPORT,"
               << report.order_id << ','
               << report.client_id << ','
               << report.client_request_id << ','
               << event_name(report.event_type) << ','
               << status_name(report.order_status) << ','
               << report.last_fill_quantity << ','
               << report.cumulative_filled_quantity << ','
               << report.leaves_quantity << ',';

        if (report.trade_id)
            output << *report.trade_id;
        else
            output << '-';

        output << ',';

        if (report.last_fill_price)
            output << *report.last_fill_price;
        else
            output << '-';

        output << ','
               << report.event_sequence << ','
               << clean_field(report.reason)
               << '\n';

        return output.str();
    }

    std::string serialize_trade(const exchange::Trade &trade)
    {
        std::ostringstream output;

        output << "TRADE,"
               << trade.id << ','
               << trade.instrument_id << ','
               << trade.buy_order_id << ','
               << trade.sell_order_id << ','
               << trade.execution_price << ','
               << trade.executed_quantity << ','
               << trade.event_sequence
               << '\n';

        return output.str();
    }

    exchange::ClientRequestId get_request_id(
        const ProtocolMessage &message)
    {
        return std::visit(
            [](const auto &request)
            {
                return request.client_request_id;
            },
            message);
    }

    std::string serialize_result(const exchange::OrderProcessingResult &result, exchange::ClientId recipient_id, exchange::ClientRequestId request_id)
    {
        std::vector<std::pair<exchange::EventSequence, std::string>> records;

        for (const auto &report : result.reports)
        {
            if (report.client_id != recipient_id)
                continue;

            records.emplace_back(
                report.event_sequence,
                serialize_report(report));
        }

        for (const auto &trade : result.trades)
        {
            records.emplace_back(
                trade.event_sequence,
                serialize_trade(trade));
        }

        std::sort(
            records.begin(),
            records.end(),
            [](const auto &a, const auto &b)
            {
                return a.first < b.first;
            });

        std::string response;

        for (const auto &record : records)
            response += record.second;

        response += "DONE," + std::to_string(request_id) + "\n";
        return response;
    }

    void flush_pending_reports(
        network::TCPServer &server,
        const std::unordered_map<exchange::ClientId, int> &client_connections,
        std::unordered_map<exchange::ClientId, std::string> &pending_reports,
        exchange::Logger *logger)
    {
        for (auto it = pending_reports.begin(); it != pending_reports.end();)
        {
            const auto connection = client_connections.find(it->first);

            if (connection == client_connections.end())
            {
                it = pending_reports.erase(it);
                continue;
            }

            try
            {
                server.send_message(connection->second, it->second);
            }
            catch (const std::exception &error)
            {
                std::cerr << "Failed to send notification to client "
                          << it->first << ": " << error.what() << '\n';

                if (logger)
                    logger->log_exchange("ERROR", error.what());
            }

            it = pending_reports.erase(it);
        }
    }
}

int main()
{
    std::unique_ptr<exchange::Logger> logger;

    try
    {
        std::signal(SIGINT, handle_signal);
        std::signal(SIGTERM, handle_signal);

        const exchange::ExchangeConfig config =
            exchange::load_config("config/exchange.conf");

        if (config.logging.enabled)
            logger = std::make_unique<exchange::Logger>(config.logging);

        exchange::Instrument instrument{1, "DEMO", 1, 1};
        exchange::MatchingEngine engine(instrument);

        std::unordered_map<exchange::ClientId, int> client_connections;
        std::unordered_map<exchange::ClientId, std::string> pending_reports;

        std::optional<exchange::ClientId> active_request_client_id;

        engine.set_event_handler(
            [&](const exchange::ExchangeEvent &event)
            {
                // Route execution reports to the owning client's connection.
                if (const auto *order_event =
                        std::get_if<exchange::OrderLogEvent>(&event))
                {
                    try
                    {
                        const auto &report = order_event->report;

                        // The requesting client receives its own reports
                        // through OrderProcessingResult.
                        // Reports belonging to other clients are queued.
                        if (!active_request_client_id ||
                            report.client_id != *active_request_client_id)
                        {
                            pending_reports[report.client_id] +=
                                serialize_report(report);
                        }
                    }
                    catch (const std::exception &error)
                    {
                        std::cerr << "Failed to queue execution report: "
                                  << error.what() << '\n';
                    }
                }

                // Logging remains independent of notification routing.
                if (logger)
                {
                    try
                    {
                        logger->log_event(event);
                    }
                    catch (const std::exception &error)
                    {
                        std::cerr << "Logging failed: "
                                  << error.what() << '\n';
                    }
                }
            });

        if (logger)
            logger->log_exchange("INFO", "Exchange started");

        network::TCPServer server(
            config.network.host,
            config.network.port,
            config.network.backlog);

        server.start();

        std::cout << "Exchange server listening on "
                  << config.network.host << ':'
                  << config.network.port << '\n';

        if (logger)
            logger->log_exchange("INFO", "TCP server started");

        std::unordered_map<int, std::unique_ptr<ClientSession>> sessions;

        exchange::ClientId next_client_id = 1;

        std::cout << "Waiting for clients...\n";

        while (running)
        {
            const auto events = server.poll_events(1000);

            for (const auto &event : events)
            {
                if (event.type == network::ClientEventType::Connected)
                {
                    const exchange::ClientId client_id = next_client_id++;

                    sessions.emplace(
                        event.client_fd,
                        std::make_unique<ClientSession>(
                            engine,
                            client_id,
                            config.network.max_message_size));

                    client_connections.emplace(client_id, event.client_fd);

                    try
                    {
                        server.send_message(
                            event.client_fd,
                            "WELCOME," + std::to_string(client_id) + "\n");
                    }
                    catch (const std::exception &error)
                    {
                        std::cerr << "Failed to initialize client connection: "
                                  << error.what() << '\n';

                        client_connections.erase(client_id);
                        sessions.erase(event.client_fd);
                        continue;
                    }

                    std::cout << "Client connected. Client ID: "
                              << client_id << '\n';

                    if (logger)
                    {
                        logger->log_exchange(
                            "INFO",
                            "Client connected: " + std::to_string(client_id));
                    }
                }
                else if (event.type == network::ClientEventType::Data)
                {
                    const auto session_it = sessions.find(event.client_fd);

                    if (session_it == sessions.end())
                        continue;

                    ClientSession &session = *session_it->second;

                    try
                    {
                        const auto messages = session.protocol.decode(event.data);

                        for (const auto &message : messages)
                        {
                            active_request_client_id = session.client_id;

                            exchange::OrderProcessingResult result;

                            try
                            {
                                result = session.handler.handle(message);
                            }
                            catch (...)
                            {
                                active_request_client_id.reset();
                                throw;
                            }

                            active_request_client_id.reset();

                            const std::string response = serialize_result(
                                result,
                                session.client_id,
                                get_request_id(message));

                            server.send_message(event.client_fd, response);

                            // Send fill notifications to other connected clients.
                            flush_pending_reports(
                                server,
                                client_connections,
                                pending_reports,
                                logger.get());
                        }
                    }
                    catch (const std::exception &error)
                    {
                        active_request_client_id.reset();

                        std::cerr << "Request processing error for client "
                                  << session.client_id << ": "
                                  << error.what() << '\n';

                        if (logger)
                            logger->log_exchange("ERROR", error.what());

                        try
                        {
                            server.send_message(
                                event.client_fd,
                                "ERROR," + clean_field(error.what()) + "\n");
                        }
                        catch (const std::exception &send_error)
                        {
                            std::cerr << "Failed to send error response: "
                                      << send_error.what() << '\n';
                        }

                        flush_pending_reports(
                            server,
                            client_connections,
                            pending_reports,
                            logger.get());
                    }
                }
                else if (event.type == network::ClientEventType::Disconnected ||
                         event.type == network::ClientEventType::Error)
                {
                    const auto session_it = sessions.find(event.client_fd);

                    if (session_it != sessions.end())
                    {
                        const exchange::ClientId client_id =
                            session_it->second->client_id;

                        const std::string message =
                            event.type == network::ClientEventType::Error
                                ? "Client connection error: " + event.error
                                : "Client disconnected";

                        std::cout << message
                                  << ". Client ID: " << client_id << '\n';

                        if (logger)
                        {
                            logger->log_exchange(
                                event.type == network::ClientEventType::Error
                                    ? "ERROR"
                                    : "INFO",
                                message + ": " + std::to_string(client_id));
                        }

                        client_connections.erase(client_id);
                        pending_reports.erase(client_id);
                        sessions.erase(session_it);
                    }
                }
            }
        }

        std::cout << "Shutting down exchange...\n";

        server.stop();
        sessions.clear();
        client_connections.clear();
        pending_reports.clear();

        if (logger)
        {
            logger->log_exchange("INFO", "TCP server stopped");
            logger->log_exchange("INFO", "Exchange stopped");
        }

        std::cout << "Exchange server stopped.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Exchange server error: "
                  << error.what() << '\n';

        if (logger)
            logger->log_exchange("ERROR", error.what());

        return 1;
    }
}
