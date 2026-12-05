#pragma once
#include "exchange_event.h"
#include "instrument.h"
#include "order.h"
#include "order_book.h"
#include "trade.h"
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

namespace exchange
{
    struct OrderProcessingResult
    {
        std::vector<Trade> trades;
        std::vector<ExecutionReport> reports;
    };

    class MatchingEngine
    {

    private:
        Instrument instrument_;
        OrderBook order_book_;
        TradeId next_trade_id_{1};
        EventSequence next_event_sequence_{1};
        std::unordered_set<OrderId> used_order_ids_;

        std::function<void(const ExchangeEvent &)> event_handler_;

        bool validate_order(const Order &order, std::string &reason) const;
        void record_order_event(OrderProcessingResult &result, const Order &order, ExecutionReport report, bool has_order_context = true);
        void record_trade_event(OrderProcessingResult &result, const Trade &trade, ClientId buy_client_id, ClientId sell_client_id);
        void dispatch_event(const ExchangeEvent &event) const;
        void match_order(Order &incoming_order, OrderProcessingResult &result);

    public:
        explicit MatchingEngine(Instrument instrument);

        void set_event_handler(std::function<void(const ExchangeEvent &)> handler);

        OrderProcessingResult submit_order(Order order);
        OrderProcessingResult cancel_order(OrderId order_id, ClientId client_id, ClientRequestId client_request_id);
        OrderProcessingResult modify_order(OrderId order_id, ClientId client_id, ClientRequestId client_request_id, Price new_price, Quantity new_total_quantity);
        const OrderBook &order_book() const;
        const Instrument &instrument() const;
    };
}