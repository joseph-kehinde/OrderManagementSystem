# Order Management System

A high-performance, thread-safe order management system (OMS) for financial markets, implemented in modern C++. This system provides a robust order book implementation with support for limit orders, market orders, and various order types.

## 🚀 Features

- **Thread-Safe Order Book**: Lock-free implementation for high throughput
- **Multiple Order Types**: Limit, market, stop, and more
- **Price-Time Priority**: Fair ordering of orders
- **Concurrent Processing**: High-performance concurrent data structures
- **Comprehensive Testing**: Extensive unit and integration tests

## 📦 Prerequisites

- C++17 or later
- CMake 3.14+
- Boost C++ Libraries
- Google Test (for testing)

## 🛠️ Building the Project

### Linux/macOS
```bash
mkdir -p build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

### Windows
```bash
mkdir build
cd build
cmake .. -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build . --config Release
```

## 📚 Documentation

### Core Components

#### Order Book
The order book maintains buy and sell orders in price-time priority. It supports:
- Add/Modify/Cancel operations
- Depth of book tracking
- Trade generation

#### Concurrent Priority Queue
A high-performance, lock-free priority queue for order processing.

### API Reference

```cpp
// Create an order book
OrderBook book("AAPL");

// Add an order
Order order = {
    .order_id = 1,
    .symbol = "AAPL",
    .side = Side::BUY,
    .price = 100.50,
    .quantity = 100
};
book.add_order(order);

// Cancel an order
book.cancel_order(1);
```

## 🧪 Running Tests

```bash
cd build
ctest --output-on-failure
```

## 📊 Performance

- **Throughput**: 1M+ orders/second
- **Latency**: < 10μs for order processing
- **Memory**: Efficient memory usage with custom allocators

## 🤝 Contributing

Contributions are welcome! Please read our [contributing guide](CONTRIBUTING.md) for details.

## 📄 License

This project is licensed under the MIT License - see the [LICENSE](LICENSE) file for details.
