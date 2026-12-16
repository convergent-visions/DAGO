#ifndef DATA_STRUCTURES__ARRAY_OF_ARRAYS_OF_INTERFACE_H
#define DATA_STRUCTURES__ARRAY_OF_ARRAYS_OF_INTERFACE_H

#include <memory>
#include <vector>
#include <stdexcept>
#include <numeric>

namespace data_structures {
 
using size_t = std::size_t;

/// @brief Exposes fixed-capacity groups stored in a contiguous buffer.
/// @details Each group has an offset and a live size. The derived type controls
/// the lifetime of the buffer and metadata.
template <typename T>
class ArrayOfArraysInterface {

public: 

    /// @brief Borrows a group and observes changes to its live size.
    /// @details The backing buffer and size entry must outlive the view.
    class NestedArrayView {
    
    public:
    
        friend ArrayOfArraysInterface;
        NestedArrayView() = delete;
        /// @brief Returns a read-only reference after checking the live size.
        const T& operator[](size_t index) const {
            checkIndex(index);
            return m_arrInMemory[index];
        }

        /// @brief Returns a writable reference after checking the live size.
        T& operator[](size_t index) {
            checkIndex(index);
            return m_arrInMemory[index];
        }

        void push_back(const T& t) {
            size_t size = *m_sizePtr;
            if (size == m_maxSize) {
                throw std::runtime_error{
                    "Nested Array View error: attempting to push back at max capacity"
                };
            }
            m_arrInMemory[size] = t;
            m_owner->resize(m_nestedArrIndex, size+1);
        }

        void push_back(T&& t) {
            size_t size = *m_sizePtr;
            if (size == m_maxSize) {
                throw std::runtime_error{
                    "Nested Array View error: attempting to push back at max capacity"
                };
            }
            m_arrInMemory[size] = std::move(t);
            m_owner->resize(m_nestedArrIndex, size+1);
        }

        template <typename... Args>
        T& emplace_back(Args&&... args) {
            size_t size = *m_sizePtr;
            if (size == m_maxSize) {
                throw std::runtime_error{
                    "Nested Array View error: attempting to push back at max capacity"
                };
            } 
            m_arrInMemory[size] = T(std::forward<Args>(args)...);
            m_owner->resize(m_nestedArrIndex, size+1);
            return m_arrInMemory[size];
        }

        inline size_t size() const {return *m_sizePtr;}
        inline size_t max_size() const {return m_maxSize;}

        /// @brief Drops the element at `index` by moving the last one into its place.
        /// @details Cheap, but it does not keep the order of the group.
        void eraseBySwappingWithLast(size_t index) {
            const size_t size = *m_sizePtr;
            if (index >= size) {
                throw std::runtime_error{
                    "Nested Array View error: attempting to erase at index " +
                    std::to_string(index) + ", while the size is " + std::to_string(size)
                };
            }
            std::swap(m_arrInMemory[index], m_arrInMemory[size-1]);
            m_owner->resize(m_nestedArrIndex, size-1);
        }

        T* begin() {return m_arrInMemory;}

        const T* cbegin() const {return m_arrInMemory;}

        T* end() {return m_arrInMemory + (*m_sizePtr);}

        const T* cend() const {return m_arrInMemory + *m_sizePtr;}

    private:    

        /// @brief Checks whether the index belongs to the current group.
        void checkIndex(size_t index) const {
            if (index >= *m_sizePtr) {
                throw std::runtime_error{"Nested Array View error: index larger than size"};
            }
        }

        // This constructor should only ever be called by the ArrayOfArraysInterface class methods.
        NestedArrayView(ArrayOfArraysInterface* owner, size_t nestedArrIndex, T* arrInMemory, size_t& size, size_t maxSize) :
            m_owner{owner}, m_nestedArrIndex{nestedArrIndex}, m_arrInMemory{arrInMemory}, m_sizePtr{&size}, m_maxSize{maxSize} {

            if (m_arrInMemory == nullptr) {
                throw std::runtime_error{
                    "Nested Array View error: passed memory address is nullptr"
                };
            } else if (m_owner == nullptr) {
                throw std::runtime_error{
                    "Nested Array View error: passed owner is nullptr"
                };
            } else if (m_sizePtr == nullptr) {
                throw std::runtime_error{
                    "Nested Array View error: passed size ptr is nullptr"
                };
            }
        }
    
        ArrayOfArraysInterface* m_owner;
        size_t m_nestedArrIndex;
        T* m_arrInMemory;
        size_t* m_sizePtr;
        size_t m_maxSize;
    };

    // TODO: add constructors with std::vector<size_t>&& types to improve efficiency.

    /// @brief Takes the live size and the capacity of every group.
    /// @details The two vectors have to be of equal length; the derived type checks that
    ///          before this constructor runs.
    ArrayOfArraysInterface(const std::vector<size_t>& arraysOfTsSizes, const std::vector<size_t>& maxSizes) :
        m_arraysOfTsSizes{new std::vector<size_t>(arraysOfTsSizes)}, 
        m_maxSizes{new std::vector<size_t>(maxSizes)} {}

    inline size_t getNumberOfNestedArrays() const {
        return m_arraysOfTsSizes->size();
    }    

    inline size_t getSizeOfArr(size_t arrIndex) const {
        assertArrIndexInRange(arrIndex);
        return (*m_arraysOfTsSizes)[arrIndex];
    }

    inline size_t getMaxSizeOfArr(size_t arrIndex) const {
        assertArrIndexInRange(arrIndex);
        return (*m_maxSizes)[arrIndex];
    }

    /// @brief Borrows the group at the given index with access to its live size.
    NestedArrayView getNestedArrayView(size_t arrIndex) {
        auto& arraysOfTsSizesRef = *m_arraysOfTsSizes;
        if (arrIndex >= arraysOfTsSizesRef.size()) {
            throw std::runtime_error{
                "Array Of Arrays error: arrIndex" + 
                std::to_string(arrIndex) + " is too large"
            };
        }
        return NestedArrayView(this, arrIndex, m_linearizedMemory + (*m_memoryOffsets)[arrIndex], arraysOfTsSizesRef[arrIndex], getMaxSizeOfArr(arrIndex));
    }

    /// @brief Sets the live size of a group, up to its capacity.
    void resize(size_t arrIndex, size_t arrNewSize) {
        assertMaxSizeNotExceeded(arrIndex, arrNewSize);
        (*m_arraysOfTsSizes)[arrIndex] = arrNewSize;
    }

    // A pure virtual destructor that is fully implemented. This is why C++ is beautiful.
    virtual ~ArrayOfArraysInterface() = 0;

protected:

    ArrayOfArraysInterface() {}

    /// @brief Rejects an index outside the groups.
    void assertArrIndexInRange(size_t arrIndex) const {
        if (arrIndex >= m_arraysOfTsSizes->size()) {
            throw std::runtime_error{
                "Array Of Arrays error: array index too large"
            };
        }
    }

    /// @brief Rejects a live size that would not fit in the group's capacity.
    void assertMaxSizeNotExceeded(size_t arrIndex, size_t newSize) const {
        assertArrIndexInRange(arrIndex);
        if ((*m_maxSizes)[arrIndex] < newSize) {
            throw std::runtime_error{
                "Array Of Arrays error: resizing array at index " + 
                std::to_string(arrIndex) + " would result in exceeding its max size"
            };
        }
    }

    T* m_linearizedMemory = nullptr;
    std::vector<size_t>* m_arraysOfTsSizes = nullptr;
    std::vector<size_t>* m_memoryOffsets = nullptr;
    std::vector<size_t>* m_maxSizes = nullptr;

};   

template <typename T> ArrayOfArraysInterface<T>::~ArrayOfArraysInterface() = default; 

}

#endif
