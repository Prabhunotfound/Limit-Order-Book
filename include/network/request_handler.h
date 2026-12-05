
#pragma once

#include "network/protocol.h"
#include "order-book/matching_engine.h"

namespace network
{
    class RequestHandler
    {
    private:
        exchange::MatchingEngine &engine_;
        exchange::ClientId client_id_;

    public:
        RequestHandler(exchange::MatchingEngine &engine, exchange::ClientId client_id);

        exchange::OrderProcessingResult handle(const ProtocolMessage &message);
    };
}
