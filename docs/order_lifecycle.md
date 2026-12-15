# Order Lifecycle

## Overview

The exchange supports three order operations:

- **Submit:** Place a new limit or market order.
- **Cancel:** Cancel an active order.
- **Modify:** Change the price or total quantity of an active order.

Orders are processed using **price-time priority**.

##  Order Lifecycle

```mermaid
stateDiagram-v2
    [*] --> Accepted
    [*] --> Rejected
    Accepted --> Open
    Open --> PartiallyFilled
    Open --> Filled
    Open --> Cancelled
    PartiallyFilled --> PartiallyFilled
    PartiallyFilled --> Filled
    PartiallyFilled --> Cancelled
```

##  Order Processing

1. **Validation:** Check order ID, instrument, side, type, price and quantity.
2. **Acceptance:** Generate an acceptance report if validation succeeds.
3. **Matching:** Match against eligible opposite-side orders using price-time priority.
4. **Resting:** Any unfilled limit-order quantity is added to the order book.
5. **Completion:** Generate execution reports and trade events.

An unfilled market-order remainder is cancelled.

## Function Call Syntax

The following are the public `MatchingEngine` methods used for order operations.

### Submit an order

**Function signature**
```cpp
OrderProcessingResult submit_order(Order order);
```

**Example**
```cpp
Order order{
    101,                    // Order ID
    1,                      // Client ID
    1001,                   // Client request ID
    1,                      // Instrument ID
    OrderSide::Buy,         // Side
    OrderType::Limit,       // Order type
    10000,                  // Limit price
    10,                     // Original quantity
    10,                     // Remaining quantity
    OrderStatus::Open       // Initial status
};

OrderProcessingResult result = engine.submit_order(order);
```

This submits a BUY limit order for 10 units at price 10000.

### Cancel an order

**Function signature**
```cpp
OrderProcessingResult cancel_order(
    OrderId order_id,
    ClientId client_id,
    ClientRequestId client_request_id
);
```

**Example**
```cpp
OrderProcessingResult result =
    engine.cancel_order(101, 1, 1002);
```

This requests cancellation of order 101 by its owning client (client 1).

### Modify an order

**Function signature**
```cpp
OrderProcessingResult modify_order(
    OrderId order_id,
    ClientId client_id,
    ClientRequestId client_request_id,
    Price new_price,
    Quantity new_total_quantity
);
```

**Example**
```cpp
OrderProcessingResult result =
    engine.modify_order(101, 1, 1003, 10100, 15);
```

This requests a change to order 101's price (10100) and total quantity (15).

**Modification and FIFO priority:**
- Reducing quantity at the same price preserves queue priority.
- Increasing quantity or changing price loses queue priority.
- A modification that crosses the opposite side may execute immediately. 