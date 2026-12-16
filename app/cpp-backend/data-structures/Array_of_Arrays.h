#ifndef DATA_STRUCTURES__ARRAY_OF_ARRAYS_H
#define DATA_STRUCTURES__ARRAY_OF_ARRAYS_H

#include "Array_of_Arrays_Interface.h"

namespace data_structures {

/// @brief An `ArrayOfArraysInterface` that owns the buffer and the metadata it exposes.
/// @details The buffer is raw memory: elements are neither constructed nor destroyed, so `T`
///          has to be trivially copyable. The object cannot be copied, only moved.
template <typename T>
class ArrayOfArrays : public ArrayOfArraysInterface<T> {

public: 

    using MaxSizesStorage = typename ArrayOfArraysInterface<T>::MaxSizesStorage;

    // TODO: add constructors with std::vector<size_t>&& types to improve efficiency.

    ArrayOfArrays(const ArrayOfArrays<T>&) = delete;
    ArrayOfArrays<T>& operator=(const ArrayOfArrays<T>&) = delete;
    ArrayOfArrays<T>& operator=(ArrayOfArrays<T>&&) = delete;

    ArrayOfArrays(ArrayOfArrays<T>&& otherArrayOfArrays) : ArrayOfArraysInterface<T>{} {

        m_arraysOfTsSizes = otherArrayOfArrays.m_arraysOfTsSizes;
        m_memoryOffsets = otherArrayOfArrays.m_memoryOffsets;
        m_maxSizesStorage = otherArrayOfArrays.m_maxSizesStorage;
        m_linearizedMemory = otherArrayOfArrays.m_linearizedMemory;
        otherArrayOfArrays.setNullptrs();
    }

    /// @brief Reserves `maxSizes[i]` slots for group `i`, of which the first `arraysOfTsSizes[i]`
    ///        count as live.
    /// @throws std::runtime_error if the two vectors differ in length or a starting size exceeds
    ///         its maximum. The check runs before anything is allocated.
    ArrayOfArrays(const std::vector<size_t>& arraysOfTsSizes, const std::vector<size_t>& maxSizes) :
        ArrayOfArraysInterface<T>{validateSizes(arraysOfTsSizes, maxSizes), maxSizes} {

        const size_t requiredSize = std::accumulate(maxSizes.begin(), maxSizes.end(), size_t{0});
        m_linearizedMemory = static_cast<T*>(malloc(requiredSize * sizeof(T)));
        initializeMemoryOffsetsField();
    }

    ~ArrayOfArrays() override {resetAndFreeMemory();}

protected:

    using ArrayOfArraysInterface<T>::m_linearizedMemory;
    using ArrayOfArraysInterface<T>::m_arraysOfTsSizes;
    using ArrayOfArraysInterface<T>::m_memoryOffsets;
    using ArrayOfArraysInterface<T>::m_maxSizesStorage;

private:

    /// @brief Rejects mismatched or oversized starting sizes before the base class is built.
    /// @details Returning the argument lets the caller run the check from the member initialiser
    ///          list, so a rejected argument leaves nothing allocated behind.
    static const std::vector<size_t>& validateSizes(
        const std::vector<size_t>& arraysOfTsSizes, const std::vector<size_t>& maxSizes
    ) {
        if (arraysOfTsSizes.size() != maxSizes.size()) {
            throw std::runtime_error{
                "Arrays Of Arrays error: size mismatch between arrays passed to constructor"
            };
        }
        for (size_t i = 0; i < arraysOfTsSizes.size(); ++i) {
            if (arraysOfTsSizes[i] > maxSizes[i]) {
                throw std::runtime_error{
                    "Arrays Of Arrays error: starting size at " +
                    std::to_string(i) + " exceeds its allowed max size"
                };
            }
        }
        return arraysOfTsSizes;
    }

    void resetAndFreeMemory() {
        free(m_linearizedMemory);
        delete m_arraysOfTsSizes;
        delete m_memoryOffsets;
        delete m_maxSizesStorage;
        setNullptrs();
    }

    void setNullptrs() {
        m_linearizedMemory = nullptr;
        m_arraysOfTsSizes = nullptr;
        m_memoryOffsets = nullptr;
        m_maxSizesStorage = nullptr;
    }

    /// @brief Lays the groups out back to back, each at the offset its capacity leaves.
    void initializeMemoryOffsetsField() {
        const auto& arraysOfTsSizesRef = *m_arraysOfTsSizes;
        const size_t n = arraysOfTsSizesRef.size();
        const bool addSizesAllowed = m_maxSizesStorage->allowsAddSizes();
        m_memoryOffsets = new std::vector<size_t>(n, 0);
        auto& memoryOffsetsRef = *m_memoryOffsets;
        for (size_t arrIndex = 1; arrIndex < n; ++arrIndex) {
            const size_t previousArrIndex = arrIndex - 1;
            memoryOffsetsRef[arrIndex] = memoryOffsetsRef[previousArrIndex] + (addSizesAllowed
                ? m_maxSizesStorage->checkMaxSizeForArray(previousArrIndex)
                : arraysOfTsSizesRef[previousArrIndex]
            );
        }
    }

};

}

#endif
