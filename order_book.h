#pragma once
// include/orderbook.h
#ifndef ORDERBOOK_H
#define ORDERBOOK_H

#include <iostream>
#include <vector>
#include <map>
#include <set>
#include <algorithm>
#include <limits>
#include <chrono>

//#include <concurrent_priority_queue.h> // Intel TBB
#include <tbb/concurrent_unordered_map.h>   // Intel TBB
#include <tbb/concurrent_queue.h>
#include <tbb/concurrent_priority_queue.h>
#include <new.h>
#include <new.h>
#include "concurrent_priority_queue.hpp"

enum class OrderType {
    LIMIT,
    MARKET,
    STOP_LOSS,
    TAKE_PROFIT,
    FOK,
    IOC
};


enum class OrderRejectionReason {
    INVALID_PRICE,
    INVALID_QUANTITY,
    MARKET_CLOSED,
    INSUFFICIENT_FUNDS, // Example for a trading system
    ORDER_TYPE_NOT_SUPPORTED,
    // ... other reasons
};

struct OrderResult {
    std::optional<int> orderId;
    std::optional<OrderRejectionReason> rejectionReason;
};

enum class OrderStatus {
    NEW,
    PENDING, // For stop-loss/take-profit orders waiting to be triggered
    PARTIALLY_FILLED,
    FILLED,
    CANCELLED,
    REJECTED
};

struct Order {
    int orderId;
    OrderType type;
    char side; // 'B' for Buy, 'S' for Sell
    double price;        // Limit price, or trigger price for stop/take profit
    int quantity;
    int filledQuantity;
    std::atomic<OrderState> status;
    OrderStatus status;
    long long timestamp;
    std::optional<double> stopLossPrice;
    std::optional<double> takeProfitPrice;

    Order(int id, OrderType t, char s, double p, int q) :
        orderId(id), type(t), side(s), price(p), quantity(q), filledQuantity(0), status(OrderStatus::NEW), timestamp(std::chrono::system_clock::now().time_since_epoch().count()),
        stopLossPrice(std::nullopt), takeProfitPrice(std::nullopt) {}

    // Add support for stop-loss and take-profit prices
    Order(int id, OrderType t, char s, double p, int q, std::optional<double> sl, std::optional<double> tp) :
        orderId(id), type(t), side(s), price(p), quantity(q), filledQuantity(0), status(OrderStatus::NEW), timestamp(std::chrono::system_clock::now().time_since_epoch().count()),
        stopLossPrice(sl), takeProfitPrice(tp) {}

    bool operator==(const Order& other) const {
        return orderId == other.orderId;
    }

    bool operator<(const Order& other) const {
        if (side == 'B' && other.side == 'B') {
            if (price != other.price) {
                return price > other.price; // Higher bid price has priority
            }
        }
        else if (side == 'S' && other.side == 'S') {
            if (price != other.price) {
                return price < other.price; // Lower ask price has priority
            }
        }
        return timestamp < other.timestamp; // FIFO for orders at the same price
    }
};


// Define a hash function for Order if using concurrent_unordered_set
struct OrderHash {
    size_t operator()(const Order& order) const {
        return std::hash<int>()(order.orderId);
    }
};

// Define an equality comparator for Order if using concurrent_unordered_set
struct OrderEquality {
    bool operator()(const Order& a, const Order& b) const {
        return a.orderId == b.orderId;
    }
};

enum class ExecutionPolicy {
    FIFO,
    PRO_RATA,
    PEG_TO_MIDPOINT // Example of a more advanced policy
};

struct Trade {
    int buyerOrderId;
    int sellerOrderId;
    double price;
    int quantity;
    long long timestamp;

    Trade(int buyerId, int sellerId, double p, int q) :
        buyerOrderId(buyerId), sellerOrderId(sellerId), price(p), quantity(q), timestamp(std::chrono::system_clock::now().time_since_epoch().count()) {}
};

enum class MatchingAlgorithmType {
    FIFO,
    PRICE_TIME_PRIORITY,
    // ... other algorithms
};
enum class OrderState {
    NEW,
    PENDING,
    PARTIALLY_FILLED,
    FILLED,
    CANCELLED,
    REJECTED
};

class OrderStateMachine {
public:
    using TransitionMap = std::map<OrderState, std::map<OrderState, std::function<bool(Order&)>>>;

    OrderStateMachine() {
        // Define valid transitions and actions
        transitions_[OrderState::NEW][OrderState::PARTIALLY_FILLED] = [](Order& order) { return order.quantity > order.filledQuantity; };
        transitions_[OrderState::NEW][OrderState::FILLED] = [](Order& order) { return order.quantity == order.filledQuantity; };
        transitions_[OrderState::NEW][OrderState::CANCELLED] = [](Order& order) { return true; };
        transitions_[OrderState::NEW][OrderState::REJECTED] = [](Order& order) { return true; };
        transitions_[OrderState::PENDING][OrderState::NEW] = [](Order& order) { return true; }; // Triggered
        transitions_[OrderState::PARTIALLY_FILLED][OrderState::FILLED] = [](Order& order) { return order.quantity == order.filledQuantity; };
        transitions_[OrderState::PARTIALLY_FILLED][OrderState::CANCELLED] = [](Order& order) { return true; };
        // ... other transitions
    }

    bool canTransition(OrderState from, OrderState to) const {
        return transitions_.count(from) && transitions_.at(from).count(to);
    }

    bool transition(Order& order, OrderState to) {
        OrderState current = order.status.load();
        if (canTransition(current, to)) {
            if (transitions_.at(current).at(to)(order)) {
                order.status.store(to);
                return true;
            }
        }
        return false;
    }

private:
    TransitionMap transitions_;
};

class OrderBook {
public:
    OrderBook(const std::string& symbol, ExecutionPolicy policy = ExecutionPolicy::FIFO);
    ~OrderBook() = default;

    OrderResult addOrder(Order order);
    bool cancelOrder(int orderId);
    bool modifyOrder(int orderId, std::optional<double> newPrice = std::nullopt, std::optional<int> newQuantity = std::nullopt,
        std::optional<double> newStopLossPrice = std::nullopt, std::optional<double> newTakeProfitPrice = std::nullopt);

    std::vector<Order> getBids() const;
    std::vector<Order> getAsks() const;
    std::vector<Trade> getTrades() const;

    double getBestBid() const;
    double getBestAsk() const;
    double getSpread() const;
    int getBidDepthAtLevel(int level) const;
    int getAskDepthAtLevel(int level) const;

    void processMarketOrder(Order& order);
    void processStopTakeProfitOrders(double currentPrice);
    void matchOrders();
    void printOrderBook() const;
    void printTrades() const;

private:
    OrderStateMachine orderStateMachine_;
    MatchingAlgorithmType matchingAlgorithm_;
    std::string symbol_;

    std::map<double, ConcurrentPriorityQueue<Order, OrderComparator>> bids_; // Price -> Priority Queue of Buy Orders
    std::map<double, ConcurrentPriorityQueue<Order, OrderComparator>> asks_; // Price -> Priority Queue of Sell Orders

    std::map<int, Order> activeOrders_;

    std::vector<Trade> tradeHistory_;
    int nextOrderId_ = 1;
    ExecutionPolicy executionPolicy_;

    void executeTrade(Order& buyer, Order& seller, double executionPrice, int executionQuantity);
    void handleFillOrKill(Order& order);
    void handleImmediateOrCancel(Order& order);

    void matchFIFO();
    void matchPriceTimePriority();
    void matchProRata(const std::map<double, std::set<Order>>& restingOrders, Order& incomingOrder, double executionPrice);
    void matchPegToMidpoint(const std::map<double, std::set<Order>>& restingOrders, Order& incomingOrder);

    void matchOrdersInternal();
    bool removeOrderFromQueue(std::map<double, ConcurrentPriorityQueue<Order, OrderComparator>>& orderMap, int orderId);
};

struct OrderComparator {
    bool operator()(const Order& a, const Order& b) const {
        return a.timestamp > b.timestamp; // Lower timestamp has higher priority
    }
};

#endif // ORDERBOOK_H


