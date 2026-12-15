# Setup and Build

## Configuration

The exchange reads its settings from `config/exchange.conf`.

```ini
[network]
host = 127.0.0.1
port = 9000
backlog = 5
max_message_size = 4096

[logging]
enabled = true
orders_log = logs/orders.log
trades_log = logs/trades.log
exchange_log = logs/exchange.log
```

| Setting | Purpose |
|---|---|
| `host` | Server bind address |
| `port` | TCP listening port |
| `backlog` | Pending connection queue limit |
| `max_message_size` | Maximum incoming message size |
| `enabled` | Enables or disables logging |
| `orders_log` | Order event log path |
| `trades_log` | Trade log path |
| `exchange_log` | Operational log path |

The configuration loader validates values and rejects invalid or unknown settings.

## Build Configuration

The project uses GNU Make and GCC with C++20.

Two build configurations are supported:

| Configuration | Compiler flags |
|---|---|
| Debug | `-O0 -g3` |
| Release | `-O3 -DNDEBUG` |

Common flags include `-Wall`, `-Wextra`, `-Wpedantic`, `-Wshadow`, `-Wconversion`, and `-pthread`.

Build artifacts are stored separately under `build/debug/` and `build/release/`.

## Build Commands

Run these commands from the project root.

| Command | Purpose |
|---|---|
| `make` | Build the debug server |
| `make release` | Build the release server |
| `make client` | Build the terminal client |
| `make test` | Build and run discovered tests |
| `make clean` | Remove debug and release build artifacts |
| `make help` | Display available targets |

The terminal client links against FTXUI libraries.

## Run the Exchange

Start the server:

```bash
make run
```

Or build and run the release server:

```bash
make release
./build/release/exchange
```

Start the terminal client in another terminal:

```bash
make run-client
```

For release mode:

```bash
make client BUILD=release
./build/release/trading_client
```

The client connects using the host and port configured in `config/exchange.conf`.

## Run Tests

Execute all discovered unit and integration tests:

```bash
make test
```

Tests are built under the selected build directory and executed sequentially.

## Typical Development Workflow

```bash
# Build server and client
make
make client

# Run tests
make test

# Start server
make run

# In another terminal, start client
make run-client
```