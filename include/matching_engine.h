
#pragma once

#include "execution_report.h"
#include "instrument.h"
#include "order.h"
#include "order_book.h"
#include "trade.h"

#include <string>
#include <unordered_set>
#include <vector>

namespace exchange
{

    struct OrderProcessingResult
    {
        bool accepted{false};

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
        EventSequence next_priority_sequence_{1};

        // Tracks every order ID ever accepted by this engine.
        // IDs remain reserved after fill or cancellation.
        std::unordered_set<OrderId> used_order_ids_;

        bool validate_order(const Order &order, std::string &reason) const;

    public:
        explicit MatchingEngine(Instrument instrument);

        OrderProcessingResult submit_order(Order order);
        OrderProcessingResult cancel_order(OrderId order_id);

        OrderProcessingResult modify_order(
            OrderId order_id,
            Price new_price,
            Quantity new_total_quantity);

        const OrderBook &order_book() const;
        const Instrument &instrument() const;
    };

}
