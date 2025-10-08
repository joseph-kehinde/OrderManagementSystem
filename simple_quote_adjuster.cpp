// --- Sophisticated Trading Logic (Example - Simple Quote Adjustment) ---
// This would typically reside in a separate trading engine or strategy component
#include <limits>
#include "order_book.hpp"

// --- Sophisticated Trading Logic (Example - Simple Quote Adjustment) ---
class SimpleQuoteAdjuster {
public:
    SimpleQuoteAdjuster(OrderBook& orderBook) : orderBook_(orderBook), lastAdjustedBid_(0.0), lastAdjustedAsk_(std::numeric_limits<double>::max()) {}

    void adjustQuotes(double currentMarketPrice) {
        double bestBid = orderBook_.getBestBid();
        double bestAsk = orderBook_.getBestAsk();
        double spread = orderBook_.getSpread();
        int bidDepthLevel1 = orderBook_.getBidDepthAtLevel(1);
        int askDepthLevel1 = orderBook_.getAskDepthAtLevel(1);

        // Example logic: If the spread is wide and there's more depth on the bid,
        // potentially place a slightly higher bid.
        if (spread > 0.05 && bidDepthLevel1 > askDepthLevel1 * 1.5 && bestBid < currentMarketPrice) {
            std::cout << "Quote Adjuster: Considering placing/adjusting bid to " << std::fixed << std::setprecision(2) << bestBid + 0.01 << std::endl;
            // In a real system, you would send an order placement/modification request here.
            lastAdjustedBid_ = bestBid + 0.01;
        }
        else if (spread > 0.05 && askDepthLevel1 > bidDepthLevel1 * 1.5 && bestAsk > currentMarketPrice) {
            std::cout << "Quote Adjuster: Considering placing/adjusting ask to " << std::fixed << std::setprecision(2) << bestAsk - 0.01 << std::endl;
            // In a real system, you would send an order placement/modification request here.
            lastAdjustedAsk_ = bestAsk - 0.01;
        }
    }

private:
    OrderBook& orderBook_;
    double lastAdjustedBid_;
    double lastAdjustedAsk_;
};

//class SimpleQuoteAdjuster {
//public:
//    SimpleQuoteAdjuster(OrderBook& orderBook) : orderBook_(orderBook), lastAdjustedBid_(0.0), lastAdjustedAsk_(std::numeric_limits<double>::max()) {}
//
//    void adjustQuotes() {
//        double bestBid = orderBook_.getBestBid();
//        double bestAsk = orderBook_.getBestAsk();
//        double spread = orderBook_.getSpread();
//        int bidDepthLevel1 = orderBook_.getBidDepthAtLevel(1);
//        int askDepthLevel1 = orderBook_.getAskDepthAtLevel(1);
//
//        // Example logic: If the spread is wide and there's more depth on the bid,
//        // potentially increase our bid (if we have one).
//        if (spread > 0.05 && bidDepthLevel1 > 100 && bestBid > 0.0 && bestBid != lastAdjustedBid_) {
//            // Logic to place/modify a bid order would go here
//            std::cout << "Quote Adjuster: Potential bid adjustment considered (Best Bid: " << bestBid << ", Spread: " << spread << ", Bid Depth Level 1: " << bidDepthLevel1 << ")" << std::endl;
//            lastAdjustedBid_ = bestBid;
//        }
//
//        // Example logic: If the spread is wide and there's more depth on the ask,
//        // potentially decrease our ask (if we have one).
//        if (spread > 0.05 && askDepthLevel1 > 100 && bestAsk < std::numeric_limits<double>::max() && bestAsk != lastAdjustedAsk_) {
//            // Logic to place/modify an ask order would go here
//            std::cout << "Quote Adjuster: Potential ask adjustment considered (Best Ask: " << bestAsk << ", Spread: " << spread << ", Ask Depth Level 1: " << askDepthLevel1 << ")" << std::endl;
//            lastAdjustedAsk_ = bestAsk;
//        }
//
//        // More sophisticated strategies could consider volume at different levels,
//        // trends in the order book, and other market signals.
//    }
//
//private:
//    OrderBook& orderBook_;
//    double lastAdjustedBid_;
//    double lastAdjustedAsk_;
//};
