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