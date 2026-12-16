#ifndef _FIXED_CONTAINERS_H_
#define _FIXED_CONTAINERS_H_

#include <stddef.h>
#include <stdint.h>

#include <algorithm>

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

// Memory that's handed out in pieces and taken back all at once.
class arena_t {
public:
    arena_t(uint8_t* buffer, size_t size)
        : buffer(buffer), size(size) {
    }

    // NULL if there's no room.
    template <typename T>
    T* alloc(size_t count) {
        size_t start = (used + alignof(T) - 1) & ~(alignof(T) - 1);
        if ((start > size) || (count > (size - start) / sizeof(T))) {
            return NULL;
        }
        used = start + count * sizeof(T);
        return (T*) (buffer + start);
    }

    void reset() { used = 0; }
    size_t bytes_used() const { return used; }

private:
    uint8_t* buffer;
    size_t size;
    size_t used = 0;
};

// An array whose room comes from an arena, taken all at once with reserve().
// push_back() returns false and does nothing when it's full.
template <typename T>
class arena_vector {
public:
    // false if the arena doesn't have room, then it's left with no room at all
    bool reserve(arena_t& arena, size_t count) {
        items = (count > 0) ? arena.alloc<T>(count) : NULL;
        size_ = 0;
        capacity = (items != NULL) ? count : 0;
        return (items != NULL) || (count == 0);
    }
    // Before the arena is reset.
    void forget() {
        items = NULL;
        size_ = 0;
        capacity = 0;
    }
    bool push_back(const T& item) {
        if (size_ == capacity) {
            return false;
        }
        items[size_++] = item;
        return true;
    }
    void clear() { size_ = 0; }
    bool empty() const { return size_ == 0; }
    size_t size() const { return size_; }
    T* data() { return items; }
    const T* data() const { return items; }
    T& operator[](size_t i) { return items[i]; }
    const T& operator[](size_t i) const { return items[i]; }
    T& back() { return items[size_ - 1]; }
    T* begin() { return items; }
    T* end() { return items + size_; }
    const T* begin() const { return items; }
    const T* end() const { return items + size_; }

private:
    T* items = NULL;
    size_t size_ = 0;
    size_t capacity = 0;
};

#endif
