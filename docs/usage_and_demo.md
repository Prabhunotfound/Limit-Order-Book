# Usage Guide and Demonstration

## 1. Overview

The exchange provides two independent executables:

- `exchange`: TCP exchange server.
- `trading_client`: Interactive terminal trading client.

The client connects to the server over TCP and supports order submission, modification, cancellation, and execution notifications.

## 2. Starting the Exchange

From the project root, build and start the server:

```bash
make
make run
```

The default configuration is:

```ini
[network]
host = 127.0.0.1
port = 9000
backlog = 5
max_message_size = 4096
```

The server listens on the configured address and port.

To build and run the Release server:

```bash
make release
./build/release/exchange
```

Keep the server terminal running while connecting clients.

## 3. Building and Starting the Trading Client

Build the client separately:

```bash
make client
```

Start it using:

```bash
make run-client
```

For a Release client:

```bash
make client BUILD=release
./build/release/trading_client
```

The server and client are separate executables and can run independently.

## 4. Trading Terminal

The terminal provides the following operations:

| Option | Operation |
|---|---|
| Place Limit Order | Submit a limit buy or sell order. |
| Place Market Order | Submit a market buy or sell order. |
| Modify Existing Order | Change an existing order's price or total quantity. |
| Cancel Existing Order | Cancel an active order. |
| View Notifications | Review received execution notifications. |
| View Session Information | View current client session information. |
| Disconnect | Close the client connection. |

Use the arrow keys to navigate and Enter to select an operation. Press `Q` or Escape to disconnect from the main menu.

The terminal displays the assigned client ID and server connection information.

## 5. Two-Client Demonstration

This demonstration verifies price-time matching and execution-report routing between independent clients.

### Step 1 — Start the server

In Terminal 1:

```bash
make run
```

### Step 2 — Connect two clients

In Terminal 2:

```bash
make run-client
```

In Terminal 3:

```bash
make run-client
```

Both clients establish independent TCP connections and receive separate client identities.

### Step 3 — Place a resting buy order

In Client A, place a limit buy order:

| Field | Value |
|---|---:|
| Side | BUY |
| Type | LIMIT |
| Price | 10000 |
| Quantity | 10 |

The order should be accepted and remain in the order book because no matching sell order is available at that price.

### Step 4 — Submit a partially matching sell order

In Client B, place a limit sell order:

| Field | Value |
|---|---:|
| Side | SELL |
| Type | LIMIT |
| Price | 10000 |
| Quantity | 4 |

The incoming sell order matches against Client A's resting buy order.

Expected outcome:

- A trade executes at price 10000.
- Executed quantity is 4.
- Client A receives a partial-fill notification.
- Client B receives its corresponding execution report.
- Client A's remaining order quantity is 6.

### Step 5 — Complete the remaining quantity

In Client B, submit another limit sell order:

| Field | Value |
|---|---:|
| Side | SELL |
| Type | LIMIT |
| Price | 10000 |
| Quantity | 6 |

Expected outcome:

- The remaining quantity of Client A's buy order is filled.
- A second trade executes at price 10000.
- Client A receives a full-fill notification.
- Client B receives its corresponding execution report.
- The resting buy order is removed from the order book.
