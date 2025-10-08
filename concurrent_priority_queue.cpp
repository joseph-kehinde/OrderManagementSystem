#ifndef CONCURRENT_PRIORITY_QUEUE_H
#define CONCURRENT_PRIORITY_QUEUE_H

#include <queue>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <atomic>
#include <optional>

/**
 * @brief A thread-safe priority queue implementation
 *
 * This class implements a concurrent priority queue that can be safely accessed
 * from multiple threads. It provides thread-safe push and pop operations.
 *
 * @tparam T The type of elements in the queue
 * @tparam Compare The comparison function to determine priority
 */
template <typename T, typename Compare = std::less<T>>
class ConcurrentPriorityQueue {
public:
    /**
     * @brief Construct a new Concurrent Priority Queue object
     *
     * @param compare The comparison function to use (default: std::less)
     */
    explicit ConcurrentPriorityQueue(const Compare& compare = Compare())
        : queue_(compare), is_closed_(false) {}

    /**
     * @brief Push an element into the queue
     *
     * @param item The item to push
     * @return true if the push was successful, false if the queue is closed
     */
    bool push(const T& item) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (is_closed_) {
            return false;
        }
        queue_.push(item);
        cv_.notify_one();
        return true;
    }

    /**
     * @brief Push an element into the queue (move version)
     *
     * @param item The item to push
     * @return true if the push was successful, false if the queue is closed
     */
    bool push(T&& item) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (is_closed_) {
            return false;
        }
        queue_.push(std::move(item));
        cv_.notify_one();
        return true;
    }

    /**
     * @brief Try to pop an element from the queue without waiting
     *
     * @return std::optional<T> The popped element, or empty if the queue is empty or closed
     */
    std::optional<T> try_pop() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty() || is_closed_) {
            return std::nullopt;
        }
        return pop_item();
    }

    /**
     * @brief Pop an element from the queue, waiting if necessary
     *
     * @param timeout_ms Maximum time to wait in milliseconds (-1 for infinite)
     * @return std::optional<T> The popped element, or empty if timeout or queue is closed
     */
    std::optional<T> pop(int timeout_ms = -1) {
        std::unique_lock<std::mutex> lock(mutex_);

        if (timeout_ms < 0) {
            // Wait indefinitely
            cv_.wait(lock, [this] { return !queue_.empty() || is_closed_; });
        }
        else {
            // Wait with timeout
            auto timeout = std::chrono::milliseconds(timeout_ms);
            cv_.wait_for(lock, timeout, [this] { return !queue_.empty() || is_closed_; });
        }

        if (queue_.empty() || is_closed_) {
            return std::nullopt;
        }

        return pop_item();
    }

    /**
     * @brief Get the size of the queue
     *
     * @return size_t The number of elements in the queue
     */
    size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.size();
    }

    /**
     * @brief Check if the queue is empty
     *
     * @return true if the queue is empty, false otherwise
     */
    bool empty() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.empty();
    }

    /**
     * @brief Close the queue, preventing new elements from being added
     */
    void close() {
        std::lock_guard<std::mutex> lock(mutex_);
        is_closed_ = true;
        cv_.notify_all();
    }

    /**
     * @brief Check if the queue is closed
     *
     * @return true if the queue is closed, false otherwise
     */
    bool is_closed() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return is_closed_;
    }

    /**
     * @brief Clear all elements from the queue
     */
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        // Replace the queue with an empty one
        std::priority_queue<T, std::vector<T>, Compare> empty_queue(queue_.comp);
        std::swap(queue_, empty_queue);
    }

private:
    // Internal method to pop an item (must be called with lock held)
    T pop_item() {
        T item = std::move(const_cast<T&>(queue_.top()));
        queue_.pop();
        return item;
    }

    std::priority_queue<T, std::vector<T>, Compare> queue_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::atomic<bool> is_closed_;
};

#endif // CONCURRENT_PRIORITY_QUEUE_H