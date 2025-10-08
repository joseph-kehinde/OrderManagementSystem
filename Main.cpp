#include "order_book.hpp"
#include "simple_quote_adjuster.cpp"

int main() {
    OrderBook book("XYZ", ExecutionPolicy::FIFO);
    SimpleQuoteAdjuster adjuster(book);

    book.addOrder(Order(0, OrderType::LIMIT, 'B', 10.00, 100));
    book.addOrder(Order(1, OrderType::LIMIT, 'S', 10.05, 150));
    book.addOrder(Order(2, OrderType::LIMIT, 'B', 9.95, 200));
    book.addOrder(Order(3, OrderType::LIMIT, 'S', 10.10, 100));
    book.addOrder(Order(4, OrderType::MARKET, 'B', 0.0, 50)); // Market buy
    book.addOrder(Order(5, OrderType::LIMIT, 'B', 10.00, 50));
    book.addOrder(Order(6, OrderType::MARKET, 'S', 0.0, 75)); // Market sell
    book.addOrder(Order(7, OrderType::STOP_LOSS, 'S', 9.90, 25));
    book.addOrder(Order(8, OrderType::TAKE_PROFIT, 'B', 10.15, 30));
    book.addOrder(Order(9, OrderType::FOK, 'B', 10.03, 100));
    book.addOrder(Order(10, OrderType::IOC, 'S', 10.06, 60));

    book.printOrderBook();
    book.printTrades();

    book.cancelOrder(0);
    std::cout << "\nAfter cancelling order 0:" << std::endl;
    book.printOrderBook();

    book.modifyOrder(1, 10.06, 200, 9.95, 10.20);
    std::cout << "\nAfter modifying order 1:" << std::endl;
    book.printOrderBook();

    book.addOrder(Order(11, OrderType::LIMIT, 'B', 10.04, 120));
    book.addOrder(Order(12, OrderType::LIMIT, 'S', 10.02, 80)); // Should match

    std::cout << "\nAfter adding more matching orders:" << std::endl;
    book.printOrderBook();
    book.printTrades();

    // Simulate market price movement to trigger stop/take profit
    std::cout << "\nSimulating market price at 9.85:" << std::endl;
    book.processStopTakeProfitOrders(9.85);
    book.printOrderBook();

    std::cout << "\nSimulating market price at 10.20:" << std::endl;
    book.processStopTakeProfitOrders(10.20);
    book.printOrderBook();

    std::cout << "\nAdjusting quotes based on market depth:" << std::endl;
    adjuster.adjustQuotes(10.03);
    book.printOrderBook();

    return 0;
}
//int main() {
//    OrderBook book("XYZ");
//
//    book.addOrder(Order(0, OrderType::LIMIT, 'B', 10.00, 100));
//    book.addOrder(Order(1, OrderType::LIMIT, 'S', 10.05, 150));
//    book.addOrder(Order(2, OrderType::LIMIT, 'B', 9.95, 200));
//    book.addOrder(Order(3, OrderType::LIMIT, 'S', 10.10, 100));
//    book.addOrder(Order(4, OrderType::MARKET, 'B', 0.0, 50)); // Market buy
//    book.addOrder(Order(5, OrderType::LIMIT, 'B', 10.00, 50));
//    book.addOrder(Order(6, OrderType::MARKET, 'S', 0.0, 75)); // Market sell
//
//    book.printOrderBook();
//
//    book.cancelOrder(0);
//    std::cout << "\nAfter cancelling order 0:" << std::endl;
//    book.printOrderBook();
//
//    book.modifyOrder(1, 10.06, 200);
//    std::cout << "\nAfter modifying order 1:" << std::endl;
//    book.printOrderBook();
//
//    book.addOrder(Order(7, OrderType::LIMIT, 'B', 10.04, 120));
//    book.addOrder(Order(8, OrderType::LIMIT, 'S', 10.02, 80)); // Should match
//
//    std::cout << "\nAfter adding more matching orders:" << std::endl;
//    book.printOrderBook();
//
//    SimpleQuoteAdjuster adjuster(book);
//    adjuster.adjustQuotes(); // Example of reacting to the order book
//
//    return 0;
//}