# Logging

The exchange writes three append-only diagnostic logs. Their paths and the global logging switch are configured in `config/exchange.conf`:

```ini
[logging]
enabled = true
orders_log = logs/orders.log
trades_log = logs/trades.log
exchange_log = logs/exchange.log
```

Set `enabled = false` to disable file logging. When disabled, the application does not construct the logger or attach an event handler, and no log files are created by the application.

- `orders.log`: accepted, rejected, modified, cancelled, partially filled and filled order events.
- `trades.log`: one row per executed trade.
- `exchange.log`: operational events such as startup, shutdown, client connections, malformed messages and socket errors.

All timestamps use `YYYY-MM-DD HH:MM:SS.mmm` in IST (UTC+05:30). Each file receives one column header when it is first created or is empty. Rows are flushed after each event. These files are diagnostic logs, not a durable event journal; they are not used for crash recovery.

## Event-driven integration

The matching engine emits structured events at the point where an order or trade event is produced. The application registers an event handler once:

```cpp
engine.set_event_handler([&logger](const ExchangeEvent &event)
                         { logger.log_event(event); });
```

The logger receives either an `OrderLogEvent` containing an order snapshot and its execution report, or a `TradeLogEvent` containing the trade and both client IDs. This preserves the order details needed for logging even when a fully filled resting order has already been removed from the order book.

Application code does not call `log_order()` or `log_trade()` after every operation. The matching engine dispatches events automatically. Operational lifecycle events, such as exchange startup and shutdown, are logged directly by the application because they are not matching-engine events.

## Failure and performance behavior

Event delivery is synchronous and uses a single callback. The logger serializes file writes with a mutex. Exceptions from an event handler are caught by the matching engine so logging cannot change the result of order matching. A failed log write is diagnostic only and does not roll back an order or trade.

This implementation intentionally has no background thread, queue, log rotation, durable journal, or recovery support. Measure the synchronous logging overhead before considering asynchronous logging. The TCP gateway can register the same event handler when it is introduced; no per-request logging calls are needed there.
