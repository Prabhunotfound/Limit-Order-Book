
#include "client/response.h"

#include <charconv>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace client
{

    namespace
    {

        std::vector<std::string> split(const std::string &message)
        {
            std::vector<std::string> fields;
            std::size_t start = 0;

            while (true)
            {
                const std::size_t end = message.find(',', start);

                fields.push_back(message.substr(
                    start,
                    end == std::string::npos ? end : end - start));

                if (end == std::string::npos)
                    break;

                start = end + 1;
            }

            return fields;
        }

        template <typename T>
        T parse_number(const std::string &value)
        {
            T result{};

            const auto [end, error] = std::from_chars(
                value.data(),
                value.data() + value.size(),
                result);

            if (error != std::errc{} || end != value.data() + value.size())
                throw std::invalid_argument("Invalid numeric field: " + value);

            return result;
        }

        OrderReport parse_report(const std::vector<std::string> &f)
        {
            if (f.size() != 13)
                throw std::invalid_argument("Invalid REPORT message");

            return {
                parse_number<std::uint64_t>(f[1]),
                parse_number<std::uint64_t>(f[2]),
                parse_number<std::uint64_t>(f[3]),
                f[4],
                f[5],
                parse_number<std::uint64_t>(f[6]),
                parse_number<std::uint64_t>(f[7]),
                parse_number<std::uint64_t>(f[8]),
                f[9],
                f[10],
                parse_number<std::uint64_t>(f[11]),
                f[12]};
        }

        TradeNotification parse_trade(const std::vector<std::string> &f)
        {
            if (f.size() != 8)
                throw std::invalid_argument("Invalid TRADE message");

            return {
                parse_number<std::uint64_t>(f[1]),
                parse_number<std::uint32_t>(f[2]),
                parse_number<std::uint64_t>(f[3]),
                parse_number<std::uint64_t>(f[4]),
                parse_number<std::int64_t>(f[5]),
                parse_number<std::uint64_t>(f[6]),
                parse_number<std::uint64_t>(f[7])};
        }

    }

    ServerMessage parse_server_message(const std::string &message)
    {
        const auto fields = split(message);

        if (fields.empty())
            throw std::invalid_argument("Empty server message");

        if (fields[0] == "REPORT")
            return parse_report(fields);

        if (fields[0] == "TRADE")
            return parse_trade(fields);

        throw std::invalid_argument("Unknown server message: " + fields[0]);
    }

    void display_server_message(const ServerMessage &message)
    {
        if (const auto *report = std::get_if<OrderReport>(&message))
        {
            std::cout << "\n";

            if (report->event == "ACCEPTED")
            {
                std::cout << "[ORDER ACCEPTED]\n";
                std::cout << "Order ID : " << report->order_id << '\n';
                std::cout << "Status   : " << report->status << '\n';
                std::cout << "Quantity : " << report->leaves_quantity << '\n';
            }
            else if (report->event == "REJECTED")
            {
                std::cout << "[ORDER REJECTED]\n";
                std::cout << "Order ID : " << report->order_id << '\n';
                std::cout << "Reason   : " << report->reason << '\n';
            }
            else if (report->event == "PARTIAL_FILL")
            {
                std::cout << "[ORDER PARTIALLY FILLED]\n";
                std::cout << "Order ID       : " << report->order_id << '\n';
                std::cout << "Last fill      : " << report->last_fill_quantity << '\n';
                std::cout << "Total filled   : " << report->cumulative_filled_quantity << '\n';
                std::cout << "Remaining      : " << report->leaves_quantity << '\n';
                if (report->fill_price != "-")
                    std::cout << "Execution price: " << report->fill_price << '\n';
            }
            else if (report->event == "FILLED")
            {
                std::cout << "[ORDER FILLED]\n";
                std::cout << "Order ID     : " << report->order_id << '\n';
                std::cout << "Total filled : " << report->cumulative_filled_quantity << '\n';
            }
            else if (report->event == "CANCELLED")
            {
                std::cout << "[ORDER CANCELLED]\n";
                std::cout << "Order ID : " << report->order_id << '\n';
            }
            else if (report->event == "MODIFIED")
            {
                std::cout << "[ORDER MODIFIED]\n";
                std::cout << "Order ID  : " << report->order_id << '\n';
                std::cout << "Remaining : " << report->leaves_quantity << '\n';
            }
            else
            {
                std::cout << "[ORDER UPDATE]\n";
                std::cout << "Order ID : " << report->order_id << '\n';
                std::cout << "Event    : " << report->event << '\n';
            }
        }
        else
        {
            const auto &trade = std::get<TradeNotification>(message);

            std::cout << "\n[TRADE EXECUTED]\n";
            std::cout << "Trade ID : " << trade.trade_id << '\n';
            std::cout << "Buy Order: " << trade.buy_order_id << '\n';
            std::cout << "Sell Order: " << trade.sell_order_id << '\n';
            std::cout << "Price    : " << trade.execution_price << '\n';
            std::cout << "Quantity : " << trade.executed_quantity << '\n';
        }
    }

}