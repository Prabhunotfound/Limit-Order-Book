#include "logger.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <system_error>
#include <variant>

namespace exchange
{
    namespace
    {
        constexpr auto ist_offset = std::chrono::minutes{330};

        void write_header(std::ofstream &file, const std::string &header)
        {
            file << header << '\n';
            file.flush();
        }
    }

    Logger::Logger(const LoggingConfig &config)
    {
        open_log(orders_file_, config.orders_log,
                 "TIME_IST                 EVENT             CLIENT       ORDER        SIDE TYPE   PRICE          QTY          FILLED       LEAVES       REASON");
        open_log(trades_file_, config.trades_log,
                 "TIME_IST                 TRADE        BUY_ORDER    SELL_ORDER   BUY_CLIENT   SELL_CLIENT  PRICE          QTY");
        open_log(exchange_file_, config.exchange_log, "TIME_IST                 LEVEL    EVENT");
    }

    void Logger::open_log(std::ofstream &file, const std::filesystem::path &path, const std::string &header)
    {
        std::error_code error;
        if (!path.parent_path().empty())
            std::filesystem::create_directories(path.parent_path(), error);
        if (error)
        {
            std::cerr << "Logger: cannot create log directory for " << path << ": " << error.message() << '\n';
            return;
        }

        const bool needs_header = !std::filesystem::exists(path, error) || (!error && std::filesystem::file_size(path, error) == 0);

        file.open(path, std::ios::out | std::ios::app);
        if (!file.is_open())
        {
            std::cerr << "Logger: cannot open " << path << '\n';
            return;
        }

        if (needs_header)
            write_header(file, header);
    }

    std::string Logger::timestamp_ist()
    {
        const auto now = std::chrono::system_clock::now();
        const auto ist = now + ist_offset;
        const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(ist.time_since_epoch()) % 1000;
        const std::time_t seconds = std::chrono::system_clock::to_time_t(ist);
        std::tm time_info{};
        gmtime_r(&seconds, &time_info);

        std::ostringstream output;
        output << std::put_time(&time_info, "%Y-%m-%d %H:%M:%S") << '.' << std::setfill('0') << std::setw(3) << milliseconds.count();
        return output.str();
    }

    std::string Logger::clean_field(const std::string &value)
    {
        std::string cleaned = value;
        for (char &character : cleaned)
        {
            if (character == '\t' || character == '\n' || character == '\r')
                character = ' ';
        }
        return cleaned;
    }

    const char *Logger::side_name(OrderSide side)
    {
        switch (side)
        {
        case OrderSide::Buy:
            return "BUY";
        case OrderSide::Sell:
            return "SELL";
        }
        return "UNKNOWN";
    }

    const char *Logger::type_name(OrderType type)
    {
        switch (type)
        {
        case OrderType::Limit:
            return "LIMIT";
        case OrderType::Market:
            return "MARKET";
        }
        return "UNKNOWN";
    }

    const char *Logger::event_name(OrderEventType event)
    {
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

    void Logger::log_event(const ExchangeEvent &event)
    {
        if (const auto *order_event = std::get_if<OrderLogEvent>(&event))
            log_order(order_event->order, order_event->report, order_event->has_order_context);
        else if (const auto *trade_event = std::get_if<TradeLogEvent>(&event))
            log_trade(trade_event->trade, trade_event->buy_client_id, trade_event->sell_client_id);
    }

    void Logger::log_order(const Order &order, const ExecutionReport &report, bool has_order_context)
    {
        const std::string timestamp = timestamp_ist();
        const Price price = report.last_fill_price.value_or(order.limit_price.value_or(0));
        const std::string reason = clean_field(report.reason);

        std::lock_guard<std::mutex> lock(mutex_);
        if (!orders_file_.is_open())
            return;

        orders_file_ << std::left << std::setw(24) << timestamp
                     << std::setw(18) << event_name(report.event_type)
                     << std::setw(13) << report.client_id
                     << std::setw(13) << report.order_id
                     << std::setw(5) << (has_order_context ? side_name(order.side) : "-")
                     << std::setw(7) << (has_order_context ? type_name(order.type) : "-")
                     << std::setw(15) << (has_order_context ? price : 0)
                     << std::setw(13) << (has_order_context ? order.original_quantity : 0)
                     << std::setw(13) << report.cumulative_filled_quantity
                     << std::setw(13) << report.leaves_quantity
                     << reason << '\n';
        orders_file_.flush();
        if (!orders_file_)
            std::cerr << "Logger: failed to write orders log\n";
    }

    void Logger::log_trade(const Trade &trade, ClientId buy_client_id, ClientId sell_client_id)
    {
        const std::string timestamp = timestamp_ist();
        std::lock_guard<std::mutex> lock(mutex_);
        if (!trades_file_.is_open())
            return;

        trades_file_ << std::left << std::setw(24) << timestamp
                     << std::setw(13) << trade.id
                     << std::setw(13) << trade.buy_order_id
                     << std::setw(13) << trade.sell_order_id
                     << std::setw(13) << buy_client_id
                     << std::setw(13) << sell_client_id
                     << std::setw(15) << trade.execution_price
                     << trade.executed_quantity << '\n';
        trades_file_.flush();
        if (!trades_file_)
            std::cerr << "Logger: failed to write trades log\n";
    }

    void Logger::log_exchange(const std::string &level, const std::string &event)
    {
        const std::string timestamp = timestamp_ist();
        const std::string clean_level = clean_field(level);
        const std::string clean_event = clean_field(event);

        std::lock_guard<std::mutex> lock(mutex_);
        if (!exchange_file_.is_open())
            return;

        exchange_file_ << std::left << std::setw(24) << timestamp
                       << std::setw(9) << clean_level << clean_event << '\n';
        exchange_file_.flush();
        if (!exchange_file_)
            std::cerr << "Logger: failed to write exchange log\n";
    }
}
