# Electronic Trading Exchange

A C++20 electronic trading exchange implementing a limit order book, price-time priority matching, and TCP-based client-server communication. It includes an interactive terminal client, multi-client order handling, diagnostic logging, and a workload generator for performance benchmarking.

## Features

- Limit and market orders
- Order submission, cancellation, and modification
- Price-time priority matching
- Partial and full order execution
- TCP-based client-server communication
- Interactive terminal trading client
- Execution reports and trade notifications
- Configurable exchange settings and diagnostic logging
- Automated workload generation and benchmarking

## Project Structure

```text
.
├── benchmarks/
│   └── workload_generator.cpp
├── config/
│   └── exchange.conf
├── docs/
├── include/
│   ├── client/
│   ├── infrastructure/
│   ├── network/
│   └── order-book/
├── src/
│   ├── client/
│   ├── infrastructure/
│   ├── network/
│   ├── order-book/
│   └── main.cpp
├── tests/
│   ├── integration/
│   └── unit/
├── logs/
├── Makefile
└── README.md
```

## Requirements

- Linux
- C++20-compatible compiler
- GNU Make

## Clone the Repo 

```bash 

git clone https://github.com/Prabhunotfound/Trading-Exchange/
cd Trading-Exchange

```

## Build and Run

```bash
# Build the exchange server
make

# Run the exchange server
make run

# Build the trading client
make client

# Run the trading client
make run-client

# Run the test suite
make test

# Build the Release version
make release
```

## Documentation

| Document | Description |
|---|---|
| [Architecture](docs/architecture.md) | Overall system architecture |
| [Order Lifecycle](docs/order_lifecycle.md) | Order processing and matching behaviour |
| [Data Flow and Protocol](docs/data_flow_and_protocol.md) | Client-server communication and message formats |
| [Setup and Build](docs/setup_and_build.md) | Configuration and build instructions |
| [Usage and Demo](docs/usage_and_demo.md) | Running the exchange and client |
| [Testing](docs/testing.md) | Test organization and validation |
| [Logging](docs/logging.md) | Logging behaviour and output |
| [Benchmark](docs/benchmark.md) | Workload generation and performance results |

## Scope

The exchange currently supports a single instrument and processes matching operations sequentially through a single-threaded server event loop. Persistent recovery, replication, and high availability are outside the current scope.