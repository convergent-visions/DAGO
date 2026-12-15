#ifndef UTILS__COUNTING_ALLOCATOR_H
#define UTILS__COUNTING_ALLOCATOR_H

#include <memory>

namespace utils {

/// @brief An allocator that keeps track of how many bytes its containers currently hold.
/// @details Allocators rebound from one another share a single counter, so the figure covers
///          every container that was built from the same original allocator.
template <typename T>
class CountingAllocator : public std::allocator<T> {

public:

    using BaseClass = std::allocator<T>;
    using std::allocator<T>::allocator;
    using std::allocator<T>::allocate;
    using std::allocator<T>::deallocate;
    using value_type = T;

    CountingAllocator() : BaseClass{} {}

    template <typename R>
    CountingAllocator(const CountingAllocator<R>& otherAllocator) :
        BaseClass{}, 
        m_bytesAllocatedPtr{otherAllocator.m_bytesAllocatedPtr} {}

    template <typename R>
    CountingAllocator(CountingAllocator<R>&& otherAllocator) :
        BaseClass{},
        m_bytesAllocatedPtr{std::move(otherAllocator.m_bytesAllocatedPtr)} {}    

    /// @brief Returns the live byte count, or zero for an allocator whose counter was moved out.
    size_t getAllocatedBytes() const {
        return m_bytesAllocatedPtr != nullptr ? *m_bytesAllocatedPtr : 0;
    }    

    T* allocate(size_t n) {
        *m_bytesAllocatedPtr += n * sizeof(T);
        return BaseClass::allocate(n);
    }

    void deallocate(T* p, size_t n) {
        *m_bytesAllocatedPtr -= n * sizeof(T);
        BaseClass::deallocate(p, n);
    }

    using propagate_on_container_copy_assignment = std::true_type;
    using propagate_on_container_move_assignment = std::true_type;
    using propagate_on_container_swap = std::true_type;

    template <class R> struct rebind {using other = CountingAllocator<R>;};

private:

    // Every rebound instantiation reaches for the counter of the one it is built from.
    template <typename R> friend class CountingAllocator;

    std::shared_ptr<size_t> m_bytesAllocatedPtr = std::make_shared<size_t>(0);
};

}

#endif
