#pragma once

// nether::Array<T>: a growable array for plain data (trivially copyable types).
// Allocates through nether::mem. Move-only, so copies are always explicit.

#include "nether/core/assert.h"
#include "nether/core/memory.h"
#include "nether/core/types.h"

#include <SDL3/SDL_stdinc.h>

#include <type_traits>

namespace nether {

template <typename T>
class Array {
    static_assert(std::is_trivially_copyable_v<T>, "nether::Array holds trivially copyable types only");

public:
    Array() = default;
    ~Array() { reset(); }

    Array(const Array&)            = delete;
    Array& operator=(const Array&) = delete;

    Array(Array&& other) noexcept : data_(other.data_), size_(other.size_), capacity_(other.capacity_) {
        other.data_     = nullptr;
        other.size_     = 0;
        other.capacity_ = 0;
    }
    Array& operator=(Array&& other) noexcept {
        if (this != &other) {
            reset();
            data_           = other.data_;
            size_           = other.size_;
            capacity_       = other.capacity_;
            other.data_     = nullptr;
            other.size_     = 0;
            other.capacity_ = 0;
        }
        return *this;
    }

    u32      size() const { return size_; }
    u32      capacity() const { return capacity_; }
    bool     empty() const { return size_ == 0; }
    T*       data() { return data_; }
    const T* data() const { return data_; }
    usize    size_bytes() const { return static_cast<usize>(size_) * sizeof(T); }

    T& operator[](u32 i) {
        NETHER_ASSERT(i < size_);
        return data_[i];
    }
    const T& operator[](u32 i) const {
        NETHER_ASSERT(i < size_);
        return data_[i];
    }

    T*       begin() { return data_; }
    T*       end() { return data_ + size_; }
    const T* begin() const { return data_; }
    const T* end() const { return data_ + size_; }

    T& back() {
        NETHER_ASSERT(size_ > 0);
        return data_[size_ - 1];
    }

    void push(const T& value) {
        if (size_ == capacity_) grow(size_ + 1);
        data_[size_++] = value;
    }

    // Appends n uninitialized elements and returns a pointer to the first.
    T* push_n(u32 n) {
        if (size_ + n > capacity_) grow(size_ + n);
        T* first = data_ + size_;
        size_ += n;
        return first;
    }

    void pop() {
        NETHER_ASSERT(size_ > 0);
        --size_;
    }

    // Removes element i by moving the last element into its place (O(1), reorders).
    void remove_swap(u32 i) {
        NETHER_ASSERT(i < size_);
        data_[i] = data_[size_ - 1];
        --size_;
    }

    // New elements are zero-filled.
    void resize(u32 n) {
        reserve(n);
        if (n > size_) SDL_memset(data_ + size_, 0, static_cast<usize>(n - size_) * sizeof(T));
        size_ = n;
    }

    void reserve(u32 n) {
        if (n <= capacity_) return;
        T* fresh = static_cast<T*>(mem::alloc(static_cast<usize>(n) * sizeof(T), alignof(T) > 16 ? alignof(T) : 16));
        if (size_ > 0) SDL_memcpy(fresh, data_, size_bytes());
        mem::free(data_);
        data_     = fresh;
        capacity_ = n;
    }

    void clear() { size_ = 0; }  // keeps capacity

    void reset() {  // frees memory
        mem::free(data_);
        data_     = nullptr;
        size_     = 0;
        capacity_ = 0;
    }

private:
    void grow(u32 min_capacity) {
        u32 c = capacity_ ? capacity_ * 2 : 8;
        if (c < min_capacity) c = min_capacity;
        reserve(c);
    }

    T*  data_     = nullptr;
    u32 size_     = 0;
    u32 capacity_ = 0;
};

}  // namespace nether
