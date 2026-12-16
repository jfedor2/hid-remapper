#ifndef _FIXED_CONTAINERS_H_
#define _FIXED_CONTAINERS_H_

#include <stdint.h>

// Containers with a capacity fixed at build time, for things that change while we run:
// nothing is allocated after boot.

// A stack. push_back() returns false and does nothing when it's full.
template <typename T, uint16_t N>
class fixed_stack {
public:
    bool empty() const { return size_ == 0; }
    uint16_t size() const { return size_; }
    T& back() { return items[size_ - 1]; }
    bool push_back(const T& item) {
        if (size_ == N) {
            return false;
        }
        items[size_++] = item;
        return true;
    }
    void pop_back() { size_--; }
    void clear() { size_ = 0; }
    T* begin() { return items; }
    T* end() { return items + size_; }
    const T* begin() const { return items; }
    const T* end() const { return items + size_; }

private:
    T items[N];
    uint16_t size_ = 0;
};

// A first in, first out queue. push() returns false and does nothing when it's full.
template <typename T, uint16_t N>
class fixed_queue {
public:
    bool empty() const { return size_ == 0; }
    uint16_t size() const { return size_; }
    const T& front() const { return items[head]; }
    bool push(const T& item) {
        if (size_ == N) {
            return false;
        }
        items[(head + size_) % N] = item;
        size_++;
        return true;
    }
    void pop() {
        head = (head + 1) % N;
        size_--;
    }
    void clear() {
        head = 0;
        size_ = 0;
    }

private:
    T items[N];
    uint16_t head = 0;
    uint16_t size_ = 0;
};

#endif
