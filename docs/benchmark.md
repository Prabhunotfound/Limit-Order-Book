# Benchmarking and Performance

## Overview

The exchange includes a concurrent TCP workload generator to measure end-to-end request processing performance.

The benchmark evaluates:
- Request throughput.
- Request-response latency.
- Matching behaviour under concurrent client activity.
- Order acceptance and rejection counts.
- Trade execution volume.
- System correctness under generated workloads.

The workload generator communicates with the exchange through the same TCP protocol used by the trading client.

## Building the Workload Generator

Build the Release executable:

```bash
make release
```

The workload generator is built separately from the exchange server.

The executable used in the examples below is:

```bash
./build/release/workload_generator
```

Start the exchange server before running a benchmark:

```bash
./build/release/exchange
```

Keep the server running in a separate terminal.

##  Workload Generator Syntax

The general command syntax is:

```bash
./build/release/workload_generator \
    [host] \
    [port] \
    [clients] \
    [orders_per_client] \
    [start_order_id] \
    [side] \
    [price] \
    [quantity] \
    [resting|matching|mixed] \
    [fixed|variable] \
    [resting_percentage]
```

All arguments are positional. Optional arguments must be supplied in order.

### Argument Reference

| Argument | Default | Description |
|---|---:|---|
| host | `127.0.0.1` | Exchange server address. |
| port | `9000` | Exchange TCP port. |
| clients | `2` | Number of concurrent client connections. |
| orders_per_client | `100` | Number of orders submitted by each client. |
| start_order_id | `1001` | Starting order ID for generated orders. |
| side | `BUY` | Base side used to construct the workload. |
| price | `10000` | Limit price used by generated orders. |
| quantity | `5` | Fixed quantity or maximum variable quantity. |
| mode | `resting` | Workload execution mode. |
| quantity_pattern | `fixed` | Quantity generation strategy. |
| resting_percentage | `70` | Percentage of resting orders in mixed mode. |

### Supported Values and Constraints

- `side`: `BUY` or `SELL`.
- `mode`: `resting`, `matching`, or `mixed`.
- `quantity_pattern`: `fixed` or `variable`.
- Maximum supported clients: 256.
- Matching mode requires an even number of clients.
- Mixed mode requires a resting percentage between 1 and 99.
- Mixed mode must generate at least one resting and one matching order.

##  Workload Modes

### Resting Mode

Generates orders intended to remain in the order book without executing trades.

Use this mode to evaluate the cost of:
- TCP request processing.
- Order validation.
- Order insertion.
- Price-level creation and maintenance.
- Order-book growth.

Example:

```bash
./build/release/workload_generator \
    127.0.0.1 9000 16 2000 100000 BUY 10000 5 resting fixed
```


### Matching Mode

Generates opposing client-side workloads to exercise order matching. The supplied side is assigned alternately between clients, so the workload contains both BUY and SELL orders.

Matching mode requires an even number of clients.
Use this mode to evaluate:
- Price matching.
- Order-book traversal.
- FIFO execution.
- Partial and full fills.
- Trade creation.
- Execution-report generation and routing.

Example:

```bash
./build/release/workload_generator \
    127.0.0.1 9000 16 2000 200000 BUY 10000 5 matching fixed
```

###  Mixed Mode

Combines resting and matching orders in one workload.

The resting_percentage argument controls the proportion of orders assigned to the resting portion. The remaining orders form the matching portion.

Example:

```bash
./build/release/workload_generator \
    127.0.0.1 9000 16 2000 300000 BUY 10000 5 mixed fixed 70
```

##  Quantity Patterns

### Fixed

Every generated order uses the supplied quantity.

Example:

```bash
./build/release/workload_generator \
    127.0.0.1 9000 16 2000 400000 BUY 10000 5 matching fixed
```

Each order has quantity 5.

### Variable

Generated quantities vary between 1 and the supplied maximum quantity.

Example:

```bash
./build/release/workload_generator \
    127.0.0.1 9000 16 2000 500000 BUY 10000 10 matching variable
```

Each generated order has a quantity in the range 1–10.

Variable quantities help evaluate matching behaviour when order sizes differ.

## Benchmark Output

The workload generator reports the following statistics.

### Execution Statistics

| Metric | Meaning |
|---|---|
| Submitted | Total requests generated. |
| Completed | Requests for which the expected completion response was received. |
| Accepted | Requests reported as accepted. |
| Rejected | Requests reported as rejected. |
| Unclassified | Requests without a recognized acceptance or rejection report. |
| Trades | Number of trade notifications received. |
| Executed quantity | Total quantity represented by received trades. |
| Failed clients | Number of client workers that encountered errors. |

### Performance Statistics

**Throughput**

$$
\text{Throughput} =
\frac{\text{Completed Requests}}{\text{Elapsed Time}}
$$

Measured in requests per second.

**Request latency**

The generator measures elapsed time from sending a request until receiving its completion delimiter.

It reports:
- Average latency.
- Minimum latency.
- Median latency (p50).
- p95 latency.
- p99 latency.
- Maximum latency.

Latency values are reported in microseconds.

These measurements represent TCP request-response latency, not isolated matching-engine execution time.

## Previously Recorded Benchmark Results

### Matching Workload

A five-run matching-only baseline was previously recorded with logging enabled.

| Metric | Median / Reported value |
|---|---:|
| Throughput | 14,764.9 requests/sec |
| Average latency | 964.83 µs |
| Minimum latency | 50.59 µs |
| p50 latency | 455.86 µs |
| p95 latency | 1,455.04 µs |
| p99 latency | 15,663.75 µs |
| Maximum latency | 43,334.30 µs |

Each run reported:
- 32,000 submitted requests.
- 32,000 completed requests.
- 32,000 accepted requests.
- 0 rejected requests.
- 16,000 trades.
- 80,000 executed quantity.
- 0 failed clients.

### Resting Workload

One initial resting-only run was recorded.

| Metric | Initial run |
|---|---:|
| Throughput | 23,250 requests/sec |
| Average latency | 646.99 µs |
| Minimum latency | 52.73 µs |
| p50 latency | 549.52 µs |
| p95 latency | 1,206.17 µs |
| p99 latency | 1,807.80 µs |
| Maximum latency | 4,203.77 µs |

The run reported:
- 32,000 submitted requests.
- 32,000 completed requests.
- 32,000 accepted requests.
- 0 rejected requests.
- 0 trades.
- 0 executed quantity.
- 0 failed clients.