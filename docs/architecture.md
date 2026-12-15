# System Architecture

## Introduction

The Mini Electronic Trading Exchange is a standalone electronic exchange implementation built in C++20.

It provides an order-matching engine, a limit order book, a TCP-based client-server interface, an interactive terminal trading client, configurable logging, and a concurrent workload generator.

The system is organized into independent components with clearly defined responsibilities. The matching engine handles exchange logic, while the network layer provides communication between clients and the exchange server.

## High-Level Architecture

The system consists of five major components:

1. Core Exchange Engine
2. Network Layer
3. Exchange Server Application
4. Trading Client
5. Infrastructure and Benchmarking

### Architecture Diagram

```mermaid
flowchart TB
    subgraph Clients["Client Applications"]
        TC["Interactive Trading Client<br/>(FTXUI)"]
        WG["Concurrent Workload Generator"]
    end

    subgraph Network["Network Layer"]
        TCP["TCP Server"]
        PROTO["Protocol Decoder"]
        RH["Request Handler"]
    end

    subgraph Application["Exchange Server Application"]
        MAIN["Server Application<br/>Client Sessions & Event Loop"]
        ROUTER["Notification Routing"]
    end

    subgraph Core["Core Exchange Engine"]
        ME["Matching Engine"]
        OB["Order Book"]
        REPORT["Execution Reports"]
        TRADE["Trade Records"]
    end

    subgraph Infrastructure["Infrastructure"]
        CONFIG["Configuration Loader"]
        LOGGER["Logger"]
    end

    TC <-->|"TCP"| TCP
    WG <-->|"TCP"| TCP

    TCP --> MAIN
    MAIN --> PROTO
    PROTO --> RH
    RH --> ME

    ME <--> OB
    ME --> REPORT
    ME --> TRADE

    ME --> ROUTER
    ROUTER --> TCP

    ME --> LOGGER
    MAIN --> LOGGER

    CONFIG --> MAIN
    CONFIG --> LOGGER
```

The diagram represents the logical component relationships. The workload generator connects directly to the TCP server and does not use the FTXUI client.

## Core Exchange Engine

The core exchange engine is responsible for processing orders and executing trades.

It is implemented primarily through:

- MatchingEngine
- OrderBook
- Order
- Trade
- ExecutionReport
- Instrument
- ExchangeEvent

###  Matching Engine

The `MatchingEngine` is the central component responsible for order processing.

Its primary operations are:

- Submit a new order.
- Cancel an existing order.
- Modify an existing order.
- Match incoming orders against resting orders.
- Generate execution reports and trade records.
- Dispatch exchange events through an event handler.

The matching engine maintains the order book and tracks trade IDs, event sequence numbers, and previously used order IDs.

### Order Book

The `OrderBook` maintains active limit orders.

It organizes orders into:

- Bid levels, ordered from highest price to lowest price.
- Ask levels, ordered from lowest price to highest price.
- FIFO queues of orders at each price level.
- An order index for locating orders by ID.

This structure supports price-time priority matching and efficient order lookup.

### Supporting Exchange Data Structures

**Order** : Represents an order submitted by a client, including its owner, instrument, side, type, price, original quantity, remaining quantity and status.

**Trade** : Represents an executed transaction between a buy order and a sell order.

**ExecutionReport** : Contains information about an order-processing event, including the event type, fill quantities, remaining quantity, trade ID and event sequence.

**Instrument** : Defines the instrument being traded and its quantity constraints.

## Network Layer

The network layer provides TCP communication between the exchange server and connected clients.

It consists of three primary components.

### TCP Server

Responsibilities:

- Create and configure the TCP listening socket.
- Bind to the configured host and port.
- Accept incoming client connections.
- Monitor connections using `poll()`.
- Receive client data.
- Send responses and notifications.
- Handle client disconnections and socket errors.

The server uses non-blocking sockets and a polling-based event mechanism.

### Protocol Decoder

The Protocol class converts incoming newline-delimited text messages into typed request objects.

It supports:

- `NewOrderRequest`
- `CancelOrderRequest`
- `ModifyOrderRequest`

The decoder maintains a receive buffer because TCP does not preserve application message boundaries. It extracts complete newline-terminated messages and validates their fields before producing request objects.

### Request Handler

The RequestHandler connects the network protocol to the matching engine.It receives a decoded protocol message and translates it into the corresponding matching-engine operation. The handler also associates each request with the client ID assigned to its TCP session.

## Exchange Server Application

It coordinates the exchange components and manages the overall application lifecycle.

Its responsibilities include:

- Loading the exchange configuration.
- Initializing the logger when enabled.
- Creating the instrument and matching engine.
- Registering the matching engine event handler.
- Initializing and starting the TCP server.
- Assigning client IDs.
- Maintaining client sessions.
- Decoding and dispatching requests.
- Serializing execution reports and trade notifications.
- Routing notifications to connected clients.
- Handling shutdown signals.

## Trading Client

It uses FTXUI to provide a terminal-based user interface. Its main responsibilities are:

- Connect to the configured exchange server.
- Receive the server-assigned client ID.
- Generate order and request IDs.
- Collect user input.
- Submit trading requests.
- Receive and parse server responses.
- Display execution reports and trade notifications.
- Display session information and pending notifications.

The client supports:

- Limit order submission.
- Market order submission.
- Order modification.
- Order cancellation.
- Viewing notifications.
- Viewing session information.
- Disconnecting from the server.

## Workload Generator

It acts as an independent TCP client application used to exercise the exchange under configurable workloads.

Its capabilities include:

- Multiple concurrent client connections.
- Configurable number of orders per client.
- Resting-only workloads.
- Matching-only workloads.
- Mixed resting and matching workloads.
- Fixed and variable order quantities.
- Order acceptance and rejection statistics.
- Trade and executed-quantity statistics.
- Request latency measurements.
- Throughput and latency percentile reporting.

The workload generator communicates through the same TCP protocol as the interactive client.