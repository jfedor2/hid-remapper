#ifndef _SCRATCH_H_
#define _SCRATCH_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <type_traits>

// Lists that only exist while we're rebuilding our tables. On the Pico variants they
// live in the unclaimed RAM above the heap (see scratch_pico.cc), so they don't leave
// holes between the things that stay. Elsewhere, or if there's no room, they're
// on the heap.

#if PICO_ON_DEVICE
// Extends the scratch area by size bytes (a multiple of 8) and returns its new start, or
// NULL if there's no room. low is the start of the block to extend, or NULL for a new
// one. Only the block that was added last can be extended.
uint8_t* scratch_claim(uint8_t* low, size_t size);
void scratch_release(uint8_t* low, uint8_t* high);
#else
static inline uint8_t* scratch_claim(uint8_t* low, size_t size) {
    return NULL;
}
static inline void scratch_release(uint8_t* low, uint8_t* high) {
}
#endif

// Fills up from the end, so new items go to the front. The order isn't
// preserved anyway, the users sort them.
template <typename T>
class scratch_list {
    static_assert(std::is_trivially_copyable<T>::value);
    static_assert(alignof(T) <= 8);

public:
    scratch_list() = default;
    scratch_list(const scratch_list&) = delete;
    scratch_list& operator=(const scratch_list&) = delete;
    ~scratch_list() { release(); }

    T* begin() { return begin_; }
    T* end() { return end_; }
    size_t size() const { return end_ - begin_; }
    bool empty() const { return begin_ == end_; }
    T& operator[](size_t i) { return begin_[i]; }

    void reserve(size_t count) {
        if (count > size()) {
            make_room((count - size()) * sizeof(T), 0);
        }
    }

    void push_back(const T& item) {
        make_room(sizeof(T), GROW_BY);
        new (--begin_) T(item);
    }

    // For use with std::unique() and std::remove_if().
    void set_end(T* new_end) { end_ = new_end; }

    // Frees the memory.
    void release() {
        free_block(low_, high_, on_heap_);
        low_ = high_ = NULL;
        begin_ = end_ = NULL;
        on_heap_ = false;
    }

private:
    static constexpr size_t GROW_BY = 512;

    uint8_t* low_ = NULL;  // the block is low_ to high_
    uint8_t* high_ = NULL;
    T* begin_ = NULL;
    T* end_ = NULL;
    bool on_heap_ = false;

    static void free_block(uint8_t* low, uint8_t* high, bool on_heap) {
        if (on_heap) {
            ::operator delete(low);
        } else if (low != NULL) {
            scratch_release(low, high);
        }
    }

    // Makes sure there's room for this many more bytes. extra: how much more to get if we have to get more.
    void make_room(size_t bytes, size_t extra) {
        size_t room = (uint8_t*) begin_ - low_;
        if (bytes <= room) {
            return;
        }
        if (!on_heap_) {
            for (size_t wanted : { bytes - room + extra, bytes - room }) {
                wanted = (wanted + 7) & ~(size_t) 7;
                uint8_t* low = scratch_claim(low_, wanted);
                if (low != NULL) {
                    if (low_ == NULL) {
                        high_ = low + wanted;
                        begin_ = end_ = (T*) high_;
                    }
                    low_ = low;
                    return;
                }
            }
        }
        size_t used = size() * sizeof(T);
        size_t capacity = used + std::max(bytes, (extra != 0) ? std::max(used / 2, extra) : 0);
        capacity = (capacity + 7) & ~(size_t) 7;
        uint8_t* low = (uint8_t*) ::operator new(capacity);
        uint8_t* high = low + capacity;
        if (used > 0) {
            memcpy(high - used, begin_, used);
        }
        free_block(low_, high_, on_heap_);
        low_ = low;
        high_ = high;
        end_ = (T*) high;
        begin_ = (T*) (high - used);
        on_heap_ = true;
    }
};

#endif
