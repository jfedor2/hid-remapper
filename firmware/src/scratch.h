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
//
// What a rebuild makes and keeps until the next one can stay at the top of that
// area too, in one block (the kept block).

struct scratch_piece_t {
    uint8_t* data;
    size_t size;  // a multiple of 8
};

#if PICO_ON_DEVICE
// Extends the scratch area by size bytes (a multiple of 8) and returns its new start, or
// NULL if there's no room. low is the start of the block to extend, or NULL for a new
// one. Only the block that was added last can be extended.
uint8_t* scratch_claim(uint8_t* low, size_t size);
void scratch_release(uint8_t* low, uint8_t* high);
// Moves the pieces next to each other at the top of the scratch area, as the new kept
// block, and sets their data to where they are now. The pieces can be in scratch blocks
// or anywhere else; there mustn't be any other scratch blocks, and the ones that hold
// the pieces are gone after this (don't release them). There mustn't be a kept block
// already. Returns false if there's no room, then nothing's changed.
bool scratch_keep(scratch_piece_t* pieces, size_t npieces);
// Gives back the kept block. If low isn't NULL, [low, high) is the only scratch block, and
// it moves to the top of the scratch area (where the kept block was); returns where it is now.
uint8_t* scratch_drop_kept(uint8_t* low, uint8_t* high);
#else
static inline uint8_t* scratch_claim(uint8_t* low, size_t size) {
    return NULL;
}
static inline void scratch_release(uint8_t* low, uint8_t* high) {
}
static inline bool scratch_keep(scratch_piece_t* pieces, size_t npieces) {
    return false;
}
static inline uint8_t* scratch_drop_kept(uint8_t* low, uint8_t* high) {
    return low;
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

    // Gives back the kept block (see scratch_drop_kept()). This list has to be the only
    // scratch block, if it has one.
    void drop_kept() {
        if ((low_ == NULL) || on_heap_) {
            scratch_drop_kept(NULL, NULL);
            return;
        }
        uint8_t* low = scratch_drop_kept(low_, high_);
        ptrdiff_t delta = low - low_;
        low_ += delta;
        high_ += delta;
        begin_ = (T*) ((uint8_t*) begin_ + delta);
        end_ = (T*) ((uint8_t*) end_ + delta);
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

// An array of the size it was reserved for, filled in order: what a rebuild makes
// before it's moved to the kept block (see scratch_keep()).
template <typename T>
class scratch_array {
    static_assert(std::is_trivially_copyable<T>::value);
    static_assert(alignof(T) <= 8);

public:
    scratch_array() = default;
    scratch_array(const scratch_array&) = delete;
    scratch_array& operator=(const scratch_array&) = delete;
    ~scratch_array() { release(); }

    T* begin() { return data_; }
    T* end() { return data_ + size_; }
    T* data() { return data_; }
    size_t size() const { return size_; }
    T& operator[](size_t i) { return data_[i]; }
    T& back() { return data_[size_ - 1]; }

    void reserve(size_t count) {
        release();
        size_t bytes = (count * sizeof(T) + 7) & ~(size_t) 7;
        if (bytes == 0) {
            return;
        }
        uint8_t* low = scratch_claim(NULL, bytes);
        on_heap_ = (low == NULL);
        if (on_heap_) {
            low = (uint8_t*) ::operator new(bytes);
        }
        low_ = low;
        high_ = low + bytes;
        data_ = (T*) low;
    }

    // There has to be room.
    void push_back(const T& item) {
        new (data_ + size_++) T(item);
    }

    // For use with std::unique().
    void set_end(T* new_end) { size_ = new_end - data_; }

    // What scratch_keep() is to move. Its size is a multiple of 8, it can include some
    // room at the end.
    scratch_piece_t piece() { return { low_, (size_t) (high_ - low_) }; }

    void release() {
        if (on_heap_) {
            ::operator delete(low_);
        } else if (low_ != NULL) {
            scratch_release(low_, high_);
        }
        reset();
    }

    // After scratch_keep(): the scratch block isn't ours any more (one on the heap is).
    void forget() {
        if (on_heap_) {
            ::operator delete(low_);
        }
        reset();
    }

private:
    void reset() {
        low_ = high_ = NULL;
        data_ = NULL;
        size_ = 0;
        on_heap_ = false;
    }

    uint8_t* low_ = NULL;
    uint8_t* high_ = NULL;
    T* data_ = NULL;
    size_t size_ = 0;
    bool on_heap_ = false;
};

#endif
