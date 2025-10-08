// src/orderbook.cpp
#include "order_book.h"
#include <iostream>
#include <iomanip>
#include <chrono>
#include <algorithm>
#include <limits>
#include <cmath> // For std::abs
#include "ConcurrentPriorityQueue.cpp"

OrderBook::OrderBook(const std::string& symbol, ExecutionPolicy policy)
    : symbol_(symbol), executionPolicy_(policy) {}

OrderResult OrderBook::addOrder(Order order) {
    if (order.price <= 0 && order.type == OrderType::LIMIT) {
        return { {}, OrderRejectionReason::INVALID_PRICE };
    }
    if (order.quantity <= 0) {
        return { {}, OrderRejectionReason::INVALID_QUANTITY };
    }
    order.orderId = nextOrderId_++;
    activeOrders_[order.orderId] = order;

    if (order.side == 'B') {
        bids_[order.price].push(order);
    }
    else if (order.side == 'S') {
        asks_[order.price].push(order);
    }

    if (order.type == OrderType::MARKET || order.type == OrderType::IOC || order.type == OrderType::FOK) {
        if (order.type == OrderType::MARKET) {
            processMarketOrder(activeOrders_[order.orderId]);
        }
        else if (order.type == OrderType::IOC) {
            handleImmediateOrCancel(activeOrders_[order.orderId]);
        }
        else if (order.type == OrderType::FOK) {
            handleFillOrKill(activeOrders_[order.orderId]);
        }
        else {
            matchOrders();
        }
    }
    else {
        matchOrders();
    }
    return { order.orderId, {} };
}


bool OrderBook::cancelOrder(int orderId) {
    bool found = false;
    for (auto& priceLevelPair : bids_) {
        if (removeOrderFromQueue(bids_, orderId)) {
            found = true;
            break;
        }
    }
    if (!found) {
        for (auto& priceLevelPair : asks_) {
            if (removeOrderFromQueue(asks_, orderId)) {
                found = true;
                break;
            }
        }
    }
    if (found) {
        auto it = activeOrders_.find(orderId);
        if (it != activeOrders_.end()) {
            orderStateMachine_.transition(it->second, OrderState::CANCELLED);
            it->second.status = OrderStatus::CANCELLED;
        }
    }
    return found;
}

bool OrderBook::removeOrderFromQueue(std::map<double, ConcurrentPriorityQueue<Order, OrderComparator>>& orderMap, int orderId) {
    std::lock_guard<std::mutex> lock(mutex_); // Assuming OrderBook has a mutex for internal consistency
    for (auto& priceQueuePair : orderMap) {
        ConcurrentPriorityQueue<Order, OrderComparator>& pq = priceQueuePair.second;
        std::priority_queue<Order, std::vector<Order>, OrderComparator> tempQueue;
        bool removed = false;
        size_t initialSize = pq.size();
        for (size_t i = 0; i < initialSize; ++i) {
            std::optional<Order> orderOpt = pq.try_pop();
            if (orderOpt.has_value()) {
                Order order = orderOpt.value();
                if (order.orderId == orderId) {
                    removed = true;
                }
                else {
                    tempQueue.push(order);
                }
            }
        }
        // Re-push the remaining elements back into the concurrent queue
        while (!tempQueue.empty()) {
            pq.push(tempQueue.top());
            tempQueue.pop();
        }
        if (removed) {
            return true;
        }
    }
    return false;
}

bool OrderBook::modifyOrder(int orderId, std::optional<double> newPrice, std::optional<int> newQuantity,
    std::optional<double> newStopLossPrice, std::optional<double> newTakeProfitPrice) {
    auto it = activeOrders_.find(orderId);
    if (it == activeOrders_.end()) {
        return false; // Order not found
    }

    Order& order = it->second;
    if (order.status == OrderStatus::FILLED || order.status == OrderStatus::CANCELLED) {
        return false; // Cannot modify filled or cancelled orders
    }

    Order updatedOrder = order;
    bool needsReinsertion = false;

    if (newPrice.has_value() && std::abs(updatedOrder.price - newPrice.value()) > std::numeric_limits<double>::epsilon()) {
        needsReinsertion = true;
        updatedOrder.price = newPrice.value();
    }
    if (newQuantity.has_value()) updatedOrder.quantity = newQuantity.value();
    if (newStopLossPrice.has_value()) updatedOrder.stopLossPrice = newStopLossPrice;
    if (newTakeProfitPrice.has_value()) updatedOrder.takeProfitPrice = newTakeProfitPrice;
    updatedOrder.filledQuantity = 0; // Reset filled quantity on modification
    updatedOrder.status = OrderStatus::NEW;
    activeOrders_[orderId] = updatedOrder;

    if (needsReinsertion) {
        if (order.side == 'B') {
            removeOrderFromQueue(bids_, orderId);
            bids_[updatedOrder.price].push(updatedOrder);
        }
        else {
            removeOrderFromQueue(asks_, orderId);
            asks_[updatedOrder.price].push(updatedOrder);
        }
        matchOrders(); // Potentially trigger matching after modification
    }
    else if (newQuantity.has_value()) {
        // If only quantity changed, we need to re-insert to maintain priority
        if (order.side == 'B') {
            removeOrderFromQueue(bids_, orderId);
            bids_[updatedOrder.price].push(updatedOrder);
        }
        else {
            removeOrderFromQueue(asks_, orderId);
            asks_[updatedOrder.price].push(updatedOrder);
        }
        matchOrders();
    }
    return true;
}

std::vector<Order> OrderBook::getBids() const {
    std::vector<Order> allBids;
    for (const auto& priceLevel : bids_) {
        std::priority_queue<Order, std::vector<Order>, OrderComparator> tempQueue;
        ConcurrentPriorityQueue<Order, OrderComparator> pq = priceLevel.second;
        size_t initialSize = pq.size();
        for (size_t i = 0; i < initialSize; ++i) {
            std::optional<Order> orderOpt = pq.try_pop();
            if (orderOpt.has_value()) {
                allBids.push_back(orderOpt.value());
                tempQueue.push(orderOpt.value());
            }
        }
        // No need to put back as we only needed a snapshot
    }
    std::sort(allBids.begin(), allBids.end(), [](const Order& a, const Order& b) {
        if (a.price != b.price) {
            return a.price > b.price;
        }
        return a.timestamp < b.timestamp;
        });
    return allBids;
}

std::vector<Order> OrderBook::getAsks() const {
    std::vector<Order> allAsks;
    for (const auto& priceLevel : asks_) {
        std::priority_queue<Order, std::vector<Order>, OrderComparator> tempQueue;
        ConcurrentPriorityQueue<Order, OrderComparator> pq = priceLevel.second;
        size_t initialSize = pq.size();
        for (size_t i = 0; i < initialSize; ++i) {
            std::optional<Order> orderOpt = pq.try_pop();
            if (orderOpt.has_value()) {
                allAsks.push_back(orderOpt.value());
                tempQueue.push(orderOpt.value());
            }
        }
        // No need to put back as we only needed a snapshot
    }
    std::sort(allAsks.begin(), allAsks.end(), [](const Order& a, const Order& b) {
        if (a.price != b.price) {
            return a.price < b.price;
        }
        return a.timestamp < b.timestamp;
        });
    return allAsks;
}


std::vector<Trade> OrderBook::getTrades() const {
    return tradeHistory_;
}

double OrderBook::getBestBid() const {
    if (bids_.empty()) {
        return 0.0;
    }
    return bids_.rbegin()->first;
}

double OrderBook::getBestAsk() const {
    if (asks_.empty()) {
        return std::numeric_limits<double>::max();
    }
    return asks_.begin()->first;
}

double OrderBook::getSpread() const {
    double bestBid = getBestBid();
    double bestAsk = getBestAsk();
    if (bestBid > 0.0 && bestAsk < std::numeric_limits<double>::max()) {
        return bestAsk - bestBid;
    }
    return std::numeric_limits<double>::max();
}

int OrderBook::getBidDepthAtLevel(int level) const {
    std::vector<Order> allBids = getBids();
    if (level <= 0 || level > allBids.size()) {
        return 0;
    }
    double price = allBids[level - 1].price;
    int depth = 0;
    for (const auto& order : allBids) {
        if (order.price == price) {
            depth += order.quantity - order.filledQuantity;
        }
        else if (order.price < price) {
            break;
        }
    }
    return depth;
}

int OrderBook::getAskDepthAtLevel(int level) const {
    std::vector<Order> allAsks = getAsks();
    if (level <= 0 || level > allAsks.size()) {
        return 0;
    }
    double price = allAsks[level - 1].price;
    int depth = 0;
    for (const auto& order : allAsks) {
        if (order.price == price) {
            depth += order.quantity - order.filledQuantity;
        }
        else if (order.price > price) {
            break;
        }
    }
    return depth;
}

void OrderBook::processStopTakeProfitOrders(double currentPrice) {
    std::vector<int> toRemove;
    for (auto const& [orderId, order] : activeOrders_) {
        if (order.status == OrderStatus::PENDING) {
            if (order.type == OrderType::STOP_LOSS) {
                if (order.side == 'B' && currentPrice >= order.price) {
                    Order triggeredOrder = order;
                    triggeredOrder.type = OrderType::MARKET; // Triggered stop-loss becomes market order
                    triggeredOrder.status = OrderStatus::NEW;
                    if (bids_.count(triggeredOrder.price)) bids_[triggeredOrder.price].insert(triggeredOrder);
                    else if (asks_.count(triggeredOrder.price)) asks_[triggeredOrder.price].insert(triggeredOrder);
                    processMarketOrder(activeOrders_[orderId]);
                    toRemove.push_back(orderId);
                }
                else if (order.side == 'S' && currentPrice <= order.price) {
                    Order triggeredOrder = order;
                    triggeredOrder.type = OrderType::MARKET; // Triggered stop-loss becomes market order
                    triggeredOrder.status = OrderStatus::NEW;
                    if (bids_.count(triggeredOrder.price)) bids_[triggeredOrder.price].insert(triggeredOrder);
                    else if (asks_.count(triggeredOrder.price)) asks_[triggeredOrder.price].insert(triggeredOrder);
                    processMarketOrder(activeOrders_[orderId]);
                    toRemove.push_back(orderId);
                }
            }
            else if (order.type == OrderType::TAKE_PROFIT) {
                if (order.side == 'B' && currentPrice >= order.price) {
                    Order triggeredOrder = order;
                    triggeredOrder.type = OrderType::LIMIT; // Triggered take-profit becomes limit order
                    triggeredOrder.status = OrderStatus::NEW;
                    bids_[triggeredOrder.price].insert(triggeredOrder);
                    matchOrders();
                    toRemove.push_back(orderId);
                }
                else if (order.side == 'S' && currentPrice <= order.price) {
                    Order triggeredOrder = order;
                    triggeredOrder.type = OrderType::LIMIT; // Triggered take-profit becomes limit order
                    triggeredOrder.status = OrderStatus::NEW;
                    asks_[triggeredOrder.price].insert(triggeredOrder);
                    matchOrders();
                    toRemove.push_back(orderId);
                }
            }
        }
        else if (order.status == OrderStatus::NEW || order.status == OrderStatus::PARTIALLY_FILLED) {
            // Check for stop-loss/take
    // src/orderbook.cpp (continued)

            if (order.stopLossPrice.has_value()) {
                if (order.side == 'B' && currentPrice <= order.stopLossPrice.value()) {
                    cancelOrder(orderId); // Or trigger a market sell
                    std::cout << "Stop-loss triggered for Buy Order ID " << orderId << " at price " << currentPrice << std::endl;
                    toRemove.push_back(orderId);
                }
                else if (order.side == 'S' && currentPrice >= order.stopLossPrice.value()) {
                    cancelOrder(orderId); // Or trigger a market buy
                    std::cout << "Stop-loss triggered for Sell Order ID " << orderId << " at price " << currentPrice << std::endl;
                    toRemove.push_back(orderId);
                }
            }

            if (order.takeProfitPrice.has_value()) {
                if (order.side == 'B' && currentPrice >= order.takeProfitPrice.value()) {
                    cancelOrder(orderId); // Or could be a limit sell at take profit price
                    std::cout << "Take-profit triggered for Buy Order ID " << orderId << " at price " << currentPrice << std::endl;
                    toRemove.push_back(orderId);
                }
                else if (order.side == 'S' && currentPrice <= order.takeProfitPrice.value()) {
                    cancelOrder(orderId); // Or could be a limit buy at take profit price
                    std::cout << "Take-profit triggered for Sell Order ID " << orderId << " at price " << currentPrice << std::endl;
                    toRemove.push_back(orderId);
                }
            }
        }
    }
    // Remove triggered stop/take profit orders from pending
    for (int id : toRemove) {
        activeOrders_.erase(id);
    }
}

void OrderBook::processMarketOrder(Order& order) {
    if (order.side == 'B') {
        while (order.quantity > order.filledQuantity && !asks_.empty()) {
            double bestAskPrice = asks_.begin()->first;
            auto& bestAskOrders = asks_.at(bestAskPrice);
            auto it = bestAskOrders.begin();
            while (it != bestAskOrders.end() && order.quantity > order.filledQuantity) {
                int fillQuantity = std::min(order.quantity - order.filledQuantity, it->quantity - it->filledQuantity);
                executeTrade(order, *it, bestAskPrice, fillQuantity);
                Order updatedAskOrder = *it;
                updatedAskOrder.filledQuantity += fillQuantity;
                if (updatedAskOrder.quantity == updatedAskOrder.filledQuantity) {
                    int orderToRemove = it->orderId;
                    it = bestAskOrders.erase(it);
                    activeOrders_.erase(orderToRemove);
                }
                else {
                    bestAskOrders.erase(it);
                    bestAskOrders.insert(updatedAskOrder);
                    it = bestAskOrders.find(updatedAskOrder);
                    ++it;
                }
            }
            if (bestAskOrders.empty()) {
                asks_.erase(bestAskPrice);
            }
        }
        if (order.quantity > order.filledQuantity && order.status != OrderStatus::FILLED) {
            order.status = OrderStatus::CANCELLED; // Could not fill completely
            std::cerr << "Warning: Market buy order " << order.orderId << " partially filled ("
                << order.filledQuantity << "/" << order.quantity << ") and cancelled due to insufficient liquidity." << std::endl;
        }
        else if (order.status != OrderStatus::CANCELLED) {
            order.status = OrderStatus::FILLED;
        }
    }
    else if (order.side == 'S') {
        while (order.quantity > order.filledQuantity && !bids_.empty()) {
            double bestBidPrice = bids_.rbegin()->first;
            auto& bestBidOrders = bids_.at(bestBidPrice);
            auto it = bestBidOrders.begin();
            while (it != bestBidOrders.end() && order.quantity > order.filledQuantity) {
                int fillQuantity = std::min(order.quantity - order.filledQuantity, it->quantity - it->filledQuantity);
                executeTrade(*it, order, bestBidPrice, fillQuantity);
                Order updatedBidOrder = *it;
                updatedBidOrder.filledQuantity += fillQuantity;
                if (updatedBidOrder.quantity == updatedBidOrder.filledQuantity) {
                    int orderToRemove = it->orderId;
                    it = bestBidOrders.erase(it);
                    activeOrders_.erase(orderToRemove);
                }
                else {
                    bestBidOrders.erase(it);
                    bestBidOrders.insert(updatedBidOrder);
                    it = bestBidOrders.find(updatedBidOrder);
                    ++it;
                }
            }
            if (bestBidOrders.empty()) {
                bids_.erase(bestBidPrice);
            }
        }
        if (order.quantity > order.filledQuantity && order.status != OrderStatus::FILLED) {
            order.status = OrderStatus::CANCELLED; // Could not fill completely
            std::cerr << "Warning: Market sell order " << order.orderId << " partially filled ("
                << order.filledQuantity << "/" << order.quantity << ") and cancelled due to insufficient liquidity." << std::endl;
        }
        else if (order.status != OrderStatus::CANCELLED) {
            order.status = OrderStatus::FILLED;
        }
    }
}

void OrderBook::matchOrders() {
    matchOrdersInternal();
}

void OrderBook::matchOrdersInternal() {
    switch (matchingAlgorithm_) {
    case MatchingAlgorithmType::FIFO:
        matchFIFO();
        break;
    case MatchingAlgorithmType::PRICE_TIME_PRIORITY:
        matchPriceTimePriority();
        break;
        // ... handle other algorithms
    }
}


void OrderBook::matchFIFO() { // make private?
    while (!bids_.empty() && !asks_.empty() && bids_.rbegin()->first >= asks_.begin()->first) {
        double bestBidPrice = bids_.rbegin()->first;
        double bestAskPrice = asks_.begin()->first;

        auto& bestBidOrders = bids_.at(bestBidPrice);
        auto& bestAskOrders = asks_.at(bestAskPrice);

        if (executionPolicy_ == ExecutionPolicy::FIFO) {
            auto bidIt = bestBidOrders.begin();
            auto askIt = bestAskOrders.begin();

            while (bidIt != bestBidOrders.end() && askIt != bestAskOrders.end()) {
                int tradeQuantity = std::min(bidIt->quantity - bidIt->filledQuantity, askIt->quantity - askIt->filledQuantity);
                executeTrade(*bidIt, *askIt, bestAskPrice, tradeQuantity); // Take the aggressor's price

                Order updatedBidOrder = *bidIt;
                updatedBidOrder.filledQuantity += tradeQuantity;
                if (updatedBidOrder.quantity == updatedBidOrder.filledQuantity) {
                    int orderToRemove = bidIt->orderId;
                    bidIt = bestBidOrders.erase(bidIt);
                    activeOrders_.erase(orderToRemove);
                }
                else {
                    bestBidOrders.erase(bidIt);
                    bestBidOrders.insert(updatedBidOrder);
                    bidIt = bestBidOrders.find(updatedBidOrder);
                    ++bidIt;
                }

                Order updatedAskOrder = *askIt;
                updatedAskOrder.filledQuantity += tradeQuantity;
                if (updatedAskOrder.quantity == updatedAskOrder.filledQuantity) {
                    int orderToRemove = askIt->orderId;
                    askIt = bestAskOrders.erase(askIt);
                    activeOrders_.erase(orderToRemove);
                }
                else {
                    bestAskOrders.erase(askIt);
                    bestAskOrders.insert(updatedAskOrder);
                    askIt = bestAskOrders.find(updatedAskOrder);
                    ++askIt;
                }

                if (bestBidOrders.empty()) bids_.erase(bestBidPrice);
                if (bestAskOrders.empty()) asks_.erase(bestAskPrice);

                if (bids_.empty() || asks_.empty() || bids_.rbegin()->first < asks_.begin()->first) {
                    break;
                }
                else {
                    bestBidPrice = bids_.rbegin()->first;
                    bestAskPrice = asks_.begin()->first;
                    if (bids_.count(bestBidPrice) && asks_.count(bestAskPrice)) {
                        bestBidOrders = bids_.at(bestBidPrice);
                        bestAskOrders = asks_.at(bestAskPrice);
                        bidIt = bestBidOrders.begin();
                        askIt = bestAskOrders.begin();
                    }
                    else {
                        break; // One side is empty
                    }
                }
            }
        }
        else if (executionPolicy_ == ExecutionPolicy::PRO_RATA) {
            matchProRata(bestBidOrders, *bestAskOrders.begin(), bestAskPrice); // Example: Pro-rata matching against the top of the book
        }
        else if (executionPolicy_ == ExecutionPolicy::PEG_TO_MIDPOINT) {
            if (!bids_.empty() && !asks_.empty()) {
                double midpoint = (bestBidPrice + bestAskPrice) / 2.0;
                // Logic to handle pegging orders would go here.
                // This might involve adjusting the order's effective price.
                // For simplicity, we'll just do a FIFO match at the midpoint if possible.
                auto bidIt = bestBidOrders.begin();
                auto askIt = bestAskOrders.begin();
                if (bidIt != bestBidOrders.end() && askIt != bestAskOrders.end() && bidIt->price >= midpoint && askIt->price <= midpoint) {
                    int tradeQuantity = std::min(bidIt->quantity - bidIt->filledQuantity, askIt->quantity - askIt->filledQuantity);
                    executeTrade(*bidIt, *askIt, midpoint, tradeQuantity);
                    Order updatedBidOrder = *bidIt;
                    updatedBidOrder.filledQuantity += tradeQuantity;
                    if (updatedBidOrder.quantity == updatedBidOrder.filledQuantity) {
                        int orderToRemove = bidIt->orderId;
                        bidIt = bestBidOrders.erase(bidIt);
                        activeOrders_.erase(orderToRemove);
                    }
                    else {
                        bestBidOrders.erase(bidIt);
                        bestBidOrders.insert(updatedBidOrder);
                        bidIt = bestBidOrders.find(updatedBidOrder);
                        ++bidIt;
                    }
                    Order updatedAskOrder = *askIt;
                    updatedAskOrder.filledQuantity += tradeQuantity;
                    if (updatedAskOrder.quantity == updatedAskOrder.filledQuantity) {
                        int orderToRemove = askIt->orderId;
                        askIt = bestAskOrders.erase(askIt);
                        activeOrders_.erase(orderToRemove);
                    }
                    else {
                        bestAskOrders.erase(askIt);
                        bestAskOrders.insert(updatedAskOrder);
                        askIt = bestAskOrders.find(updatedAskOrder);
                        ++askIt;
                    }
                    if (bestBidOrders.empty()) bids_.erase(bestBidPrice);
                    if (bestAskOrders.empty()) asks_.erase(bestAskPrice);
                }
            }
        }

        if (bids_.count(bestBidPrice) && bids_.at(bestBidPrice).empty()) bids_.erase(bestBidPrice);
        if (asks_.count(bestAskPrice) && asks_.at(bestAskPrice).empty()) asks_.erase(bestAskPrice);
    }
}

void OrderBook::matchPriceTimePriority() {
    // Logic that prioritizes by price, then by time (already inherent in the priority queue)
    while (!bids_.empty() && !asks_.empty() && bids_.rbegin()->first >= asks_.begin()->first) {
        double bestBidPrice = bids_.rbegin()->first;
        double bestAskPrice = asks_.begin()->first;

        tbb::concurrent_priority_queue<Order, OrderComparator>& bidQueue = bids_.at(bestBidPrice);
        tbb::concurrent_priority_queue<Order, OrderComparator>& askQueue = asks_.at(bestAskPrice);

        Order topBid, topAsk;
        if (bidQueue.try_pop(topBid) && askQueue.try_pop(topAsk)) {
            int tradeQuantity = std::min(topBid.quantity - topBid.filledQuantity, topAsk.quantity - topAsk.filledQuantity);
            executeTrade(topBid, topAsk, bestAskPrice, tradeQuantity); // Example: Buyer takes seller's price

            if (topBid.quantity > topBid.filledQuantity) bidQueue.push(topBid);
            if (topAsk.quantity > topAsk.filledQuantity) askQueue.push(topAsk);
        }
        else {
            if (topBid.quantity > topBid.filledQuantity) bidQueue.push(topBid);
            if (topAsk.quantity > topAsk.filledQuantity) askQueue.push(topAsk);
            break; // No matching orders at the top
        }
        // Consider how to handle empty price levels in concurrent maps
    }
}

void OrderBook::matchProRata(const std::map<double, std::set<Order>>& restingOrders, Order& incomingOrder, double executionPrice) {
    if (restingOrders.empty()) return;

    int totalRestingQuantity = 0;
    std::vector<Order*> matchableRestingOrders;
    for (const auto& order : restingOrders.at(executionPrice)) {
        if (order.quantity > order.filledQuantity) {
            totalRestingQuantity += order.quantity - order.filledQuantity;
            matchableRestingOrders.push_back(const_cast<Order*>(&order));
        }
    }

    int remainingIncomingQuantity = incomingOrder.quantity - incomingOrder.filledQuantity;

    for (Order* restingOrder : matchableRestingOrders) {
        if (remainingIncomingQuantity <= 0) break;

        int canFill = restingOrder->quantity - restingOrder->filledQuantity;
        int fillQuantity = 0;
        if (totalRestingQuantity > 0) {
            fillQuantity = std::floor(static_cast<double>(canFill) / totalRestingQuantity * remainingIncomingQuantity);
            fillQuantity = std::min(fillQuantity, remainingIncomingQuantity);
        }
        else if (canFill > 0 && remainingIncomingQuantity > 0) {
            fillQuantity = std::min(canFill, remainingIncomingQuantity);
        }

        if (fillQuantity > 0) {
            executeTrade(incomingOrder.side == 'B' ? incomingOrder : *restingOrder,
                incomingOrder.side == 'S' ? incomingOrder : *restingOrder,
                executionPrice, fillQuantity);
            remainingIncomingQuantity -= fillQuantity;
            if (restingOrder->quantity == restingOrder->filledQuantity) {
                activeOrders_.erase(restingOrder->orderId);
                // Need to remove from bids_/asks_ as well - complex with const map
            }
        }
    }
    if (remainingIncomingQuantity > 0 && incomingOrder.type == OrderType::IOC) {
        incomingOrder.status = OrderStatus::CANCELLED;
    }
    else if (incomingOrder.quantity == incomingOrder.filledQuantity) {
        incomingOrder.status = OrderStatus::FILLED;
    }
}

void OrderBook::handleFillOrKill(Order& order) {
    if (order.side == 'B') {
        int availableAtBestAsk = 0;
        if (!asks_.empty()) {
            for (const auto& ask : asks_.begin()->second) {
                availableAtBestAsk += ask.quantity - ask.filledQuantity;
            }
            if (availableAtBestAsk >= order.quantity) {
                processMarketOrder(order); // Attempt to fill immediately
                if (order.status != OrderStatus::FILLED) {
                    order.status = OrderStatus::REJECTED;
                    std::cerr << "Warning: FOK buy order " << order.orderId << " rejected - insufficient liquidity at best ask." << std::endl;
                    // Remove from active orders?
                }
            }
            else {
                order.status = OrderStatus::REJECTED;
                std::cerr << "Warning: FOK buy order " << order.orderId << " rejected - insufficient total liquidity at best ask." << std::endl;
                // Remove from active orders?
            }
        }
        else {
            order.status = OrderStatus::REJECTED;
            std::cerr << "Warning: FOK buy order " << order.orderId << " rejected - no asks in order book." << std::endl;
            // Remove from active orders?
        }
    }
    else if (order.side == 'S') {
        int availableAtBestBid = 0;
        if (!bids_.empty()) {
            for (const auto& bid : bids_.rbegin()->second) {
                availableAtBestBid += bid.quantity - bid.filledQuantity;
            }
            if (availableAtBestBid >= order.quantity) {
                processMarketOrder(order); // Attempt to fill immediately
                if (order.status != OrderStatus::FILLED) {
                    order.status = OrderStatus::REJECTED;
                    std::cerr << "Warning: FOK sell order " << order.orderId << " rejected - insufficient liquidity at best bid." << std::endl;
                    // Remove from active orders?
                }
            }
            else {
                order.status = OrderStatus::REJECTED;
                std::cerr << "Warning: FOK sell order " << order.orderId << " rejected - insufficient total liquidity at best bid." << std::endl;
                // Remove from active orders?
            }
        }
        else {
            order.status = OrderStatus::REJECTED;
            std::cerr << "Warning: FOK sell order " << order.orderId << " rejected - no bids in order book." << std::endl;
            // Remove from active orders?
        }
    }
    if (order.status == OrderStatus::REJECTED) {
        activeOrders_.erase(order.orderId);
        // No need to remove from bids_/asks_ as it wasn't added
    }
}

void OrderBook::handleImmediateOrCancel(Order& order) {
    if (order.type == OrderType::MARKET) {
        processMarketOrder(order);
        if (order.status != OrderStatus::FILLED) {
            order.status = OrderStatus::CANCELLED;
            std::cerr << "Warning: IOC market order " << order.orderId << " partially filled and cancelled." << std::endl;
        }
    }
    else {
        // Attempt to match as much as possible immediately
        if (order.side == 'B') {
            while (order.quantity > order.filledQuantity && !asks_.empty() && order.price >= asks_.begin()->first) {
                double bestAskPrice = asks_.begin()->first;
                auto& bestAskOrders = asks_.at(bestAskPrice);
                auto it = bestAskOrders.begin();
                while (it != bestAskOrders.end() && order.quantity > order.filledQuantity) {
                    int fillQuantity = std::min(order.quantity - order.filledQuantity, it->quantity - it->filledQuantity);
                    executeTrade(order, *it, bestAskPrice, fillQuantity);
                    Order updatedAskOrder = *it;
                    updatedAskOrder.filledQuantity += fillQuantity;
                    if (updatedAskOrder.quantity == updatedAskOrder.filledQuantity) {
                        int orderToRemove = it->orderId;
                        it = bestAsk
                            // src/orderbook.cpp (continued)
                            it = bestAskOrders.erase(it);
                        activeOrders_.erase(orderToRemove);
                    }
                    else {
                        bestAskOrders.erase(it);
                        bestAskOrders.insert(updatedAskOrder);
                        it = bestAskOrders.find(updatedAskOrder);
                        ++it;
                    }
                }
                if (bestAskOrders.empty()) {
                    asks_.erase(bestAskPrice);
                }
            }
        }
        else if (order.side == 'S') {
            while (order.quantity > order.filledQuantity && !bids_.empty() && order.price <= bids_.rbegin()->first) {
                double bestBidPrice = bids_.rbegin()->first;
                auto& bestBidOrders = bids_.at(bestBidPrice);
                auto it = bestBidOrders.begin();
                while (it != bestBidOrders.end() && order.quantity > order.filledQuantity) {
                    int fillQuantity = std::min(order.quantity - order.filledQuantity, it->quantity - it->filledQuantity);
                    executeTrade(*it, order, bestBidPrice, fillQuantity);
                    Order updatedBidOrder = *it;
                    updatedBidOrder.filledQuantity += fillQuantity;
                    if (updatedBidOrder.quantity == updatedBidOrder.filledQuantity) {
                        int orderToRemove = it->orderId;
                        it = bestBidOrders.erase(it);
                        activeOrders_.erase(orderToRemove);
                    }
                    else {
                        bestBidOrders.erase(it);
                        bestBidOrders.insert(updatedBidOrder);
                        it = bestBidOrders.find(updatedBidOrder);
                        ++it;
                    }
                }
                if (bestBidOrders.empty()) {
                    bids_.erase(bestBidPrice);
                }
            }
        }
        if (order.quantity > order.filledQuantity) {
            order.status = OrderStatus::CANCELLED;
            std::cerr << "Warning: IOC limit order " << order.orderId << " partially filled and cancelled." << std::endl;
        }
        else if (order.status != OrderStatus::CANCELLED) {
            order.status = OrderStatus::FILLED;
        }
    }
}

void OrderBook::executeTrade(Order& buyer, Order& seller, double executionPrice, int executionQuantity) {
    buyer.filledQuantity += executionQuantity;
    seller.filledQuantity += executionQuantity;

    orderStateMachine_.transition(buyer, buyer.quantity == buyer.filledQuantity ? OrderState::FILLED : OrderState::PARTIALLY_FILLED);
    orderStateMachine_.transition(seller, seller.quantity == seller.filledQuantity ? OrderState::FILLED : OrderState::PARTIALLY_FILLED);

    tradeHistory_.emplace_back(buyer.orderId, seller.orderId, executionPrice, executionQuantity);
    std::cout << "Trade executed: Buy Order ID " << buyer.orderId << " (" << buyer.filledQuantity << "/" << buyer.quantity << "), "
        << "Sell Order ID " << seller.orderId << " (" << seller.filledQuantity << "/" << seller.quantity << ") "
        << "@ Price " << std::fixed << std::setprecision(2) << executionPrice << ", Quantity " << executionQuantity << std::endl;
    if (buyer.quantity == buyer.filledQuantity) buyer.status = OrderStatus::FILLED;
    if (seller.quantity == seller.filledQuantity) seller.status = OrderStatus::FILLED;
}

void OrderBook::printOrderBook() const {
    std::cout << "Order Book for " << symbol_ << ":" << std::endl;
    std::cout << "---------------------------------" << std::endl;
    std::cout << "Bids:" << std::endl;
    if (bids_.empty()) {
        std::cout << "  No bids" << std::endl;
    }
    else {
        std::vector<std::pair<double, int>> bidLevels;
        for (const auto& priceLevel : bids_) {
            int totalQuantity = 0;
            for (const auto& order : priceLevel.second) {
                totalQuantity += order.quantity - order.filledQuantity;
            }
            bidLevels.push_back({ priceLevel.first, totalQuantity });
        }
        std::sort(bidLevels.rbegin(), bidLevels.rend()); // Sort by price descending
        for (const auto& level : bidLevels) {
            std::cout << "  Price: " << std::fixed << std::setprecision(2) << level.first << ", Size: " << level.second << std::endl;
        }
    }
    std::cout << "---------------------------------" << std::endl;
    std::cout << "Asks:" << std::endl;
    if (asks_.empty()) {
        std::cout << "  No asks" << std::endl;
    }
    else {
        std::vector<std::pair<double, int>> askLevels;
        for (const auto& priceLevel : asks_) {
            int totalQuantity = 0;
            for (const auto& order : priceLevel.second) {
                totalQuantity += order.quantity - order.filledQuantity;
            }
            askLevels.push_back({ priceLevel.first, totalQuantity });
        }
        std::sort(askLevels.begin(), askLevels.end()); // Sort by price ascending
        for (const auto& level : askLevels) {
            std::cout << "  Price: " << std::fixed << std::setprecision(2) << level.first << ", Size: " << level.second << std::endl;
        }
    }
    std::cout << "---------------------------------" << std::endl;
    std::cout << "Best Bid: " << std::fixed << std::setprecision(2) << getBestBid() << std::endl;
    std::cout << "Best Ask: " << std::fixed << std::setprecision(2) << getBestAsk() << std::endl;
    std::cout << "Spread:   " << std::fixed << std::setprecision(2) << getSpread() << std::endl;
    std::cout << "---------------------------------" << std::endl;
}

void OrderBook::printTrades() const {
    std::cout << "Trade History for " << symbol_ << ":" << std::endl;
    if (tradeHistory_.empty()) {
        std::cout << "  No trades executed yet." << std::endl;
    }
    else {
        std::cout << std::left << std::setw(12) << "Timestamp" << std::setw(12) << "Buyer ID"
            << std::setw(12) << "Seller ID" << std::setw(10) << "Price" << std::setw(10) << "Quantity" << std::endl;
        std::cout << std::setfill('-') << std::setw(56) << "" << std::setfill(' ') << std::endl;
        for (const auto& trade : tradeHistory_) {
            auto time = std::chrono::system_clock::now();
            time -= std::chrono::nanoseconds(trade.timestamp % 1000000000); // Remove nanosecond part for cleaner output
            std::time_t tt = std::chrono::system_clock::to_time_t(time);
            std::cout << std::left << std::setw(12) << std::put_time(std::localtime(&tt), "%H:%M:%S")
                << std::setw(12) << trade.buyerOrderId << std::setw(12) << trade.sellerOrderId
                << std::setw(10) << std::fixed << std::setprecision(2) << trade.price
                << std::setw(10) << trade.quantity << std::endl;
        }
    }
    std::cout << "---------------------------------" << std::endl;
}




//// src/orderbook.cpp
//#include "order_book.hpp"
//#include <iostream>
//#include <iomanip>
//#include <chrono>
//#include <algorithm>
//
//OrderBook::OrderBook(const std::string& symbol) : symbol_(symbol) {}
//
//int OrderBook::addOrder(Order order) {
//    order.orderId = nextOrderId_++;
//    activeOrders_[order.orderId] = order;
//
//    if (order.side == 'B') {
//        bids_[order.price].insert(order);
//    }
//    else if (order.side == 'S') {
//        asks_[order.price].insert(order);
//    }
//
//    if (order.type == OrderType::MARKET) {
//        processMarketOrder(activeOrders_[order.orderId]);
//    }
//    else {
//        matchOrders();
//    }
//
//    return order.orderId;
//}
//
//bool OrderBook::cancelOrder(int orderId) {
//    auto it = activeOrders_.find(orderId);
//    if (it == activeOrders_.end()) {
//        return false; // Order not found
//    }
//
//    Order& order = it->second;
//    if (order.side == 'B') {
//        auto& priceLevel = bids_[order.price];
//        for (auto it_set = priceLevel.begin(); it_set != priceLevel.end(); ++it_set) {
//            if (it_set->orderId == orderId) {
//                priceLevel.erase(it_set);
//                break;
//            }
//        }
//        if (priceLevel.empty()) {
//            bids_.erase(order.price);
//        }
//    }
//    else if (order.side == 'S') {
//        auto& priceLevel = asks_[order.price];
//        for (auto it_set = priceLevel.begin(); it_set != priceLevel.end(); ++it_set) {
//            if (it_set->orderId == orderId) {
//                priceLevel.erase(it_set);
//                break;
//            }
//        }
//        if (priceLevel.empty()) {
//            asks_.erase(order.price);
//        }
//    }
//    order.status = OrderStatus::CANCELLED;
//    return true;
//}
//
//bool OrderBook::modifyOrder(int orderId, double newPrice, int newQuantity) {
//    auto it = activeOrders_.find(orderId);
//    if (it == activeOrders_.end()) {
//        return false; // Order not found
//    }
//
//    Order& order = it->second;
//    if (order.status == OrderStatus::FILLED || order.status == OrderStatus::CANCELLED) {
//        return false; // Cannot modify filled or cancelled orders
//    }
//
//    if (order.side == 'B') {
//        auto& priceLevel = bids_[order.price];
//        for (auto it_set = priceLevel.begin(); it_set != priceLevel.end(); ++it_set) {
//            if (it_set->orderId == orderId) {
//                Order updatedOrder = *it_set;
//                priceLevel.erase(it_set);
//                if (priceLevel.empty()) {
//                    bids_.erase(order.price);
//                }
//                updatedOrder.price = newPrice;
//                updatedOrder.quantity = newQuantity;
//                updatedOrder.filledQuantity = 0; // Reset filled quantity on modification
//                updatedOrder.status = OrderStatus::NEW;
//                bids_[newPrice].insert(updatedOrder);
//                activeOrders_[orderId] = updatedOrder;
//                matchOrders();
//                return true;
//            }
//        }
//    }
//    else if (order.side == 'S') {
//        auto& priceLevel = asks_[order.price];
//        for (auto it_set = priceLevel.begin(); it_set != priceLevel.end(); ++it_set) {
//            if (it_set->orderId == orderId) {
//                Order updatedOrder = *it_set;
//                priceLevel.erase(it_set);
//                if (priceLevel.empty()) {
//                    asks_.erase(order.price);
//                }
//                updatedOrder.price = newPrice;
//                updatedOrder.quantity = newQuantity;
//                updatedOrder.filledQuantity = 0; // Reset filled quantity on modification
//                updatedOrder.status = OrderStatus::NEW;
//                asks_[newPrice].insert(updatedOrder);
//                activeOrders_[orderId] = updatedOrder;
//                matchOrders();
//                return true;
//            }
//        }
//    }
//    return false; // Should not reach here if order was found
//}
//
//std::vector<Order> OrderBook::getBids() const {
//    std::vector<Order> allBids;
//    for (const auto& priceLevel : bids_) {
//        allBids.insert(allBids.end(), priceLevel.second.begin(), priceLevel.second.end());
//    }
//    std::sort(allBids.begin(), allBids.end(), [](const Order& a, const Order& b) {
//        if (a.price != b.price) {
//            return a.price > b.price;
//        }
//        return a.timestamp < b.timestamp;
//        });
//    return allBids;
//}
//
//std::vector<Order> OrderBook::getAsks() const {
//    std::vector<Order> allAsks;
//    for (const auto& priceLevel : asks_) {
//        allAsks.insert(allAsks.end(), priceLevel.second.begin(), priceLevel.second.end());
//    }
//    std::sort(allAsks.begin(), allAsks.end(), [](const Order& a, const Order& b) {
//        if (a.price != b.price) {
//            return a.price < b.price;
//        }
//        return a.timestamp < b.timestamp;
//        });
//    return allAsks;
//}
//
//double OrderBook::getBestBid() const {
//    if (bids_.empty()) {
//        return 0.0; // Or some other indicator of no bids
//    }
//    return bids_.rbegin()->first;
//}
//
//double OrderBook::getBestAsk() const {
//    if (asks_.empty()) {
//        return std::numeric_limits<double>::max(); // Or some other indicator of no asks
//    }
//    return asks_.begin()->first;
//}
//
//double OrderBook::getSpread() const {
//    double bestBid = getBestBid();
//    double bestAsk = getBestAsk();
//    if (bestBid > 0.0 && bestAsk < std::numeric_limits<double>::max()) {
//        return bestAsk - bestBid;
//    }
//    return std::numeric_limits<double>::max(); // Or some other indicator
//}
//
//int OrderBook::getBidDepthAtLevel(int level) const {
//    if (bids_.empty() || level <= 0) {
//        return 0;
//    }
//    auto it = bids_.rbegin();
//    for (int i = 1; i < level; ++i) {
//        if (std::next(it) == bids_.rend()) {
//            return 0;
//        }
//        ++it;
//    }
//    int depth = 0;
//    for (const auto& order : it->second) {
//        depth += order.quantity - order.filledQuantity;
//    }
//    return depth;
//}
//
//int OrderBook::getAskDepthAtLevel(int level) const {
//    if (asks_.empty() || level <= 0) {
//        return 0;
//    }
//    auto it = asks_.begin();
//    for (int i = 1; i < level; ++i) {
//        if (std::next(it) == asks_.end()) {
//            return 0;
//        }
//        ++it;
//    }
//    int depth = 0;
//    for (const auto& order : it->second) {
//        depth += order.quantity - order.filledQuantity;
//    }
//    return depth;
//}
//
//void OrderBook::processMarketOrder(Order& order) {
//    if (order.side == 'B') {
//        while (order.quantity > order.filledQuantity && !asks_.empty()) {
//            double bestAskPrice = asks_.begin()->first;
//            auto& bestAskOrders = asks_.at(bestAskPrice);
//            auto it = bestAskOrders.begin();
//            while (it != bestAskOrders.end() && order.quantity > order.filledQuantity) {
//                int fillQuantity = std::min(order.quantity - order.filledQuantity, it->quantity - it->filledQuantity);
//                executeTrade(order, *it, bestAskPrice, fillQuantity);
//                Order updatedAskOrder = *it;
//                updatedAskOrder.filledQuantity += fillQuantity;
//                if (updatedAskOrder.quantity == updatedAskOrder.filledQuantity) {
//                    int orderToRemove = it->orderId;
//                    it = bestAskOrders.erase(it);
//                    activeOrders_[orderToRemove].status = OrderStatus::FILLED;
//                }
//                else {
//                    bestAskOrders.erase(it);
//                    bestAskOrders.insert(updatedAskOrder);
//                    it = bestAskOrders.find(updatedAskOrder); // Find the updated order
//                    ++it;
//                }
//            }
//            if (bestAskOrders.empty()) {
//                asks_.erase(bestAskPrice);
//            }
//        }
//        if (order.quantity > order.filledQuantity && order.status != OrderStatus::FILLED) {
//            order.status = OrderStatus::CANCELLED; // Could not fill completely
//            std::cerr << "Warning: Market buy order " << order.orderId << " partially filled ("
//                << order.filledQuantity << "/" << order.quantity << ") and cancelled due to insufficient liquidity." << std::endl;
//        }
//        else if (order.status != OrderStatus::CANCELLED) {
//            order.status = OrderStatus::FILLED;
//        }
//    }
//    else if (order.side == 'S') {
//        while (order.quantity > order.filledQuantity && !bids_.empty()) {
//            double bestBidPrice = bids_.rbegin()->first;
//            auto& bestBidOrders = bids_.at(bestBidPrice);
//            auto it = bestBidOrders.begin();
//            while (it != bestBidOrders.end() && order.quantity > order.filledQuantity) {
//                int fillQuantity = std::min(order.quantity - order.filledQuantity, it->quantity - it->filledQuantity);
//                executeTrade(*it, order, bestBidPrice, fillQuantity);
//                Order updatedBidOrder = *it;
//                updatedBidOrder.filledQuantity += fillQuantity;
//                if (updatedBidOrder.quantity == updatedBidOrder.filledQuantity) {
//                    int orderToRemove = it->orderId;
//                    it = bestBidOrders.erase(it);
//                    activeOrders_[orderToRemove].status = OrderStatus::FILLED;
//                }
//                else {
//                    bestBidOrders.erase(it);
//                    bestBidOrders.insert(updatedBidOrder);
//                    it = bestBidOrders.find(updatedBidOrder); // Find the updated order
//                    ++it;
//                }
//            }
//            if (bestBidOrders.empty()) {
//                bids_.erase(bestBidPrice);
//            }
//        }
//        if (order.quantity > order.filledQuantity && order.status != OrderStatus::FILLED) {
//            order.status = OrderStatus::CANCELLED; // Could not fill completely
//            std::cerr << "Warning: Market sell order " << order.orderId << " partially filled ("
//                << order.filledQuantity << "/" << order.quantity << ") and cancelled due to insufficient liquidity." << std::endl;
//        }
//        else if (order.status != OrderStatus::CANCELLED) {
//            order.status = OrderStatus::FILLED;
//        }
//    }
//}
//
//void OrderBook::matchOrders() {
//    while (!bids_.empty() && !asks_.empty() && bids_.rbegin()->first >= asks_.begin()->first) {
//        double bestBidPrice = bids_.rbegin()->first;
//        double bestAskPrice = asks_.begin()->first;
//
//        auto& bestBidOrders = bids_.at(bestBidPrice);
//        auto& bestAskOrders = asks_.at(bestAskPrice);
//
//        auto bidIt = bestBidOrders.begin();
//        auto askIt = bestAskOrders.begin();
//
//        while (bidIt != bestBidOrders.end() && askIt != bestAskOrders.end()) {
//            int tradeQuantity = std::min(bidIt->quantity - bidIt->filledQuantity, askIt->quantity - askIt->filledQuantity);
//            executeTrade(*bidIt, *askIt, bestAskPrice, tradeQuantity); // Use the aggressor's price (ask for buyer)
//
//            Order updatedBidOrder = *bidIt;
//            updatedBidOrder.filledQuantity += tradeQuantity;
//            if (updatedBidOrder.quantity == updatedBidOrder.filledQuantity) {
//                int orderToRemove = bidIt->orderId;
//                bidIt = bestBidOrders.erase(bidIt);
//                activeOrders_[orderToRemove].status = OrderStatus::FILLED;
//            }
//            else {
//                bestBidOrders.erase(bidIt);
//                bestBidOrders.insert(updatedBidOrder);
//                bidIt = bestBidOrders.find(updatedBidOrder);
//                ++bidIt;
//            }
//
//            Order updatedAskOrder = *askIt;
//            updatedAskOrder.filledQuantity += tradeQuantity;
//            if (updatedAskOrder.quantity == updatedAskOrder.filledQuantity) {
//                int orderToRemove = askIt->orderId;
//                askIt = bestAskOrders.erase(askIt);
//                activeOrders_[orderToRemove].status = OrderStatus::FILLED;
//            }
//            else {
//                bestAskOrders.erase(askIt);
//                bestAskOrders.insert(updatedAskOrder);
//                askIt = bestAskOrders.find(updatedAskOrder);
//                ++askIt;
//            }
//
//            if (bestBidOrders.empty()) bids_.erase(bestBidPrice);
//            if (bestAskOrders.empty()) asks_.erase(bestAskPrice);
//
//            if (bids_.empty() || asks_.empty() || bids_.rbegin()->first < asks_.begin()->first) {
//                break;
//            }
//            else {
//                bestBidPrice = bids_.rbegin()->first;
//                bestAskPrice = asks_.begin()->first;
//                if (bids_.count(bestBidPrice) && asks_.count(bestAskPrice)) {
//                    bestBidOrders = bids_.at(bestBidPrice);
//                    bestAskOrders = asks_.at(bestAskPrice);
//                    bidIt = bestBidOrders.begin();
//                    askIt = bestAskOrders.begin();
//                }
//                else {
//                    break; // One side is empty
//                }
//            }
//        }
//        if (bids_.count(bestBidPrice) && bids_.at(bestBidPrice).empty()) 
//            bids_.erase(bestBidPrice);
//        if (asks_.count(bestAskPrice) && asks_.at(bestAskPrice).empty()) 
//            asks_.erase(bestAskPrice);
//    
//    }
//}
//
//void OrderBook::executeTrade(Order& buyer, Order& seller, double executionPrice, int executionQuantity) {
//    buyer.filledQuantity += executionQuantity;
//    seller.filledQuantity += executionQuantity;
//    std::cout << "Trade executed: Buy Order ID " << buyer.orderId << " (" << buyer.filledQuantity << "/" << buyer.quantity << "), "
//        << "Sell Order ID " << seller.orderId << " (" << seller.filledQuantity << "/" << seller.quantity << ") "
//        << "@ Price " << std::fixed << std::setprecision(2) << executionPrice << ", Quantity " << executionQuantity << std::endl;
//    if (buyer.quantity == buyer.filledQuantity) buyer.status = OrderStatus::FILLED;
//    if (seller.quantity == seller.filledQuantity) seller.status = OrderStatus::FILLED;
//}
//
//void OrderBook::printOrderBook() const {
//    std::cout << "Order Book for " << symbol_ << ":" << std::endl;
//    std::cout << "---------------------------------" << std::endl;
//    std::cout << "Bids:" << std::endl;
//    if (bids_.empty()) {
//        std::cout << "  No bids" << std::endl;
//    }
//    else {
//        std::vector<std::pair<double, int>> bidLevels;
//        for (const auto& priceLevel : bids_) {
//            int totalQuantity = 0;
//            for (const auto& order : priceLevel.second) {
//                totalQuantity += order.quantity - order.filledQuantity;
//            }
//            bidLevels.push_back({ priceLevel.first, totalQuantity });
//        }
//        std::sort(bidLevels.rbegin(), bidLevels.rend()); // Sort by price descending
//        for (const auto& level : bidLevels) {
//            std::cout << "  Price: " << std::fixed << std::setprecision(2) << level.first << ", Size: " << level.second << std::endl;
//        }
//    }
//    std::cout << "---------------------------------" << std::endl;
//    std::cout << "Asks:" << std::endl;
//    if (asks_.empty()) {
//        std::cout << "  No asks" << std::endl;
//    }
//    else {
//        std::vector<std::pair<double, int>> askLevels;
//        for (const auto& priceLevel : asks_) {
//            int totalQuantity = 0;
//            for (const auto& order : priceLevel.second) {
//                totalQuantity += order.quantity - order.filledQuantity;
//            }
//            askLevels.push_back({ priceLevel.first, totalQuantity });
//        }
//        std::sort(askLevels.begin(), askLevels.end()); // Sort by price ascending
//        for (const auto& level : askLevels) {
//            std::cout << "  Price: " << std::fixed << std::setprecision(2) << level.first << ", Size: " << level.second << std::endl;
//        }
//    }
//    std::cout << "---------------------------------" << std::endl;
//    std::cout << "Best Bid: " << std::fixed << std::setprecision(2) << getBestBid() << std::endl;
//    std::cout << "Best Ask: " << std::fixed << std::setprecision(2) << getBestAsk() << std::endl;
//    std::cout << "Spread:   " << std::fixed << std::setprecision(2) << getSpread() << std::endl;
//    std::cout << "---------------------------------" << std::endl;
//}
//
//
//
