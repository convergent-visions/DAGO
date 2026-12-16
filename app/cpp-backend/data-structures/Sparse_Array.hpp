#ifndef DATA_STRUCTURES__SPARSE_ARRAY_H
#define DATA_STRUCTURES__SPARSE_ARRAY_H

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "../utils/Counting_Allocator.h"

namespace data_structures {

using size_t = std::size_t;

template <typename T>
using CountingAllocator = utils::CountingAllocator<T>;
template <typename T>
using MemCountingMap = std::unordered_map<size_t, T, std::hash<size_t>, std::equal_to<size_t>, utils::CountingAllocator<std::pair<size_t, T>>>;


// TODO: decide if should use `shared_ptr` to read memory and get a more precise read or use
// `mem_allocated` = `bucket_count` * `sizeof(void*)` + `size()` * (`sizeof(size_t)` + `sizeof(T)` + 2*`sizeof(void*)`)
// and get rougher read but in a more optimal way

/// @brief An array of `n` slots that starts out as a map and turns into a vector once the map
///        costs more memory than the vector would.
/// @details Reading a slot that holds nothing writes the default value into it, so even the const
///          accessors may allocate; the array models a dense range filled in lazily, not a set.
template <typename T, bool AutoOptimizing = true>
class SparseArray {

public:

    using VariantT = std::variant<std::vector<std::optional<T>>, MemCountingMap<T>>;

    /// @brief Walks the filled slots in whichever of the two representations is in use.
    class Iterator {

        friend class SparseArray;

    private:
        
        Iterator() = delete;

        Iterator(std::vector<std::optional<T>>& vector, size_t startingIndex = 0) : 
            m_optVector{std::ref(vector)}, m_optMap{std::nullopt}, 
            m_optVectorIndex{startingIndex}, m_optMapIterator{std::nullopt} {
            
            const size_t n = vector.size();
            while (m_optVectorIndex.value() < n && !vector[m_optVectorIndex.value()].has_value())  {
                ++(m_optVectorIndex.value());
            }   
        }

        Iterator(MemCountingMap<T>& map) : 
            m_optVector{std::nullopt}, m_optMap{std::ref(map)},
            m_optVectorIndex{std::nullopt}, m_optMapIterator{map.begin()} {}

        Iterator(MemCountingMap<T>& map, const typename MemCountingMap<T>::iterator startingMapIterator) : 
            m_optVector{std::nullopt}, m_optMap{std::ref(map)},
            m_optVectorIndex{std::nullopt}, m_optMapIterator{startingMapIterator} {}

        /// @brief Advances the vector index to the next filled slot, or to the end.
        void advanceToNextFilledSlot() {
            auto& vector = m_optVector.value().get();
            const size_t n = vector.size();
            ++(m_optVectorIndex.value());
            while (m_optVectorIndex.value() != n && !vector[m_optVectorIndex.value()].has_value()) {
                ++(m_optVectorIndex.value());
            }
        }

    public:

        Iterator& operator++() {
            if (m_optMap.has_value()) {
                ++(m_optMapIterator.value());
                return *this;
            }
            advanceToNextFilledSlot();
            return *this;
        }  
        
        Iterator operator++(int) {
            Iterator iteratorStateBeforeIncrementing(*this);
            operator++();
            return iteratorStateBeforeIncrementing;
        }

        bool operator==(const Iterator& otherIterator) const {
            if (m_optVector.has_value() != otherIterator.m_optVector.has_value()) {
                throw std::runtime_error{
                    "Sparse Array Iterator error: cannot compare iterators of different underlying type"
                };
            } else if (m_optVector.has_value() && &(m_optVector.value().get()) != &(otherIterator.m_optVector.value().get())) {
                return false;
            } else if (m_optMap.has_value() && &(m_optMap.value().get()) != &(otherIterator.m_optMap.value().get())) {
                return false;
            } else if (m_optVector.has_value()) {
                return m_optVectorIndex.value() == otherIterator.m_optVectorIndex.value();
            } else {
                return m_optMapIterator.value() == otherIterator.m_optMapIterator.value();
            }
        }

        bool operator!=(const Iterator& otherIterator) const {
            return !(operator==(otherIterator));
        }

        /// @brief Returns the slot index together with a pointer to the value held there.
        std::pair<size_t, T*> getIndexAndValuePtr() {
            if (m_optVector.has_value()) {
                return {
                    m_optVectorIndex.value(), 
                    &(m_optVector.value().get()[m_optVectorIndex.value()].value())
                };
            } else {
                return {
                    m_optMapIterator.value()->first, &(m_optMapIterator.value()->second)
                };
            }
        }

        T* operator->() {
            return &operator*();
        }

        const T& operator*() const {
            return const_cast<Iterator*>(this)->operator*();
        }

        T& operator*() {
            if (m_optVector.has_value()) return m_optVector.value().get()[m_optVectorIndex.value()].value();
            else return m_optMapIterator.value()->second;
        }

    private:

        std::optional<std::reference_wrapper<std::vector<std::optional<T>>>> m_optVector;
        std::optional<std::reference_wrapper<MemCountingMap<T>>> m_optMap;

        std::optional<size_t> m_optVectorIndex;
        std::optional<typename MemCountingMap<T>::iterator> m_optMapIterator;

    };

    SparseArray() = delete;
    SparseArray(size_t n, const T& defaultValue = {}) : 
        m_variantDataStorage{MemCountingMap<T>()}, m_logicalN{n}, m_defaultValue{defaultValue} {}

    T getDefaultValue() const {return m_defaultValue;}

    size_t size() const {return m_logicalN;}

    Iterator begin() {
        if (MemCountingMap<T>* castedToMapPtr = std::get_if<MemCountingMap<T>>(&m_variantDataStorage); 
            castedToMapPtr != nullptr) {

            return Iterator(*castedToMapPtr);
        } else {
            return Iterator(std::get<std::vector<std::optional<T>>>(m_variantDataStorage));
        }
    }

    Iterator end() {
        if (MemCountingMap<T>* castedToMapPtr = std::get_if<MemCountingMap<T>>(&m_variantDataStorage); 
            castedToMapPtr != nullptr) {

            return Iterator(*castedToMapPtr, castedToMapPtr->end());
        } else {
            auto& castedToVector = std::get<std::vector<std::optional<T>>>(m_variantDataStorage);
            return Iterator(castedToVector, castedToVector.size());
        }
    }

    /// @brief Reads a slot; an empty slot is filled with the default value first.
    const T& operator[](size_t i) const {
        return const_cast<SparseArray&>(*this)[i];
    }

    /// @brief Reads or writes a slot, filling an empty one with the default value.
    T& operator[](size_t i) {
        if (MemCountingMap<T>* castedToMapPtr = std::get_if<MemCountingMap<T>>(&m_variantDataStorage);
            castedToMapPtr != nullptr) {

            auto& castedToMap = *castedToMapPtr;
            if (castedToMap.find(i) == castedToMap.end()) {
                castedToMap[i] = m_defaultValue;
                if (!(AutoOptimizing && isMapWorthTurningIntoVector())) {
                    return castedToMap[i];
                }
                transformFromMapToVector();
            } else {
                return castedToMap[i];
            }
        }

        auto& castedToVector = std::get<std::vector<std::optional<T>>>(m_variantDataStorage);
        if (!castedToVector[i].has_value()) castedToVector[i] = m_defaultValue;
        return castedToVector[i].value();
    }

    /// @brief Tells whether a slot has been filled, without filling it.
    bool hasDataAt(size_t i) const {
        const MemCountingMap<T>* castedToMapPtr = std::get_if<MemCountingMap<T>>(&m_variantDataStorage);
        if (castedToMapPtr != nullptr) {
            return castedToMapPtr->find(i) != castedToMapPtr->end();
        }
        return (std::get<std::vector<std::optional<T>>>(m_variantDataStorage)[i]).has_value();
    }

    T dataAtOr(size_t i, const T& t) const {
        if (hasDataAt(i)) return operator[](i);
        return t;
    }

    T dataAtOr(size_t i, T&& t) const {
        if (hasDataAt(i)) return operator[](i);
        return std::move(t);
    }

    T dataAtOrDefault(size_t i) const {
        if (hasDataAt(i)) return operator[](i);
        return m_defaultValue;
    }

    /// @brief Turns the map into a vector if the map has grown past what the vector would cost.
    void optimize() {
        if (std::holds_alternative<std::vector<std::optional<T>>>(m_variantDataStorage)) {
            return;
        }
        if (isMapWorthTurningIntoVector()) {
            transformFromMapToVector();
        }
    }

private:

    size_t getAllocatedBytesInCaseOfMap() const {
        return (std::get<MemCountingMap<T>>(
            m_variantDataStorage
        )).get_allocator().getAllocatedBytes();
    }

    /// @brief Compares what the map holds now with what the dense vector would take.
    bool isMapWorthTurningIntoVector() const {
        return getAllocatedBytesInCaseOfMap() >= m_logicalN * sizeof(std::optional<T>);
    }

    void transformFromMapToVector() {
        std::vector<std::optional<T>> rowDataAsVector(m_logicalN, std::nullopt);
        auto& castedToMap = std::get<MemCountingMap<T>>(m_variantDataStorage);
        for (auto& [i, t] : castedToMap) {
            rowDataAsVector[i] = std::move(t);
        }
        m_variantDataStorage.template emplace<std::vector<std::optional<T>>>(std::move(rowDataAsVector));
    }

    VariantT m_variantDataStorage;
    size_t m_logicalN; 
    T m_defaultValue;

};

}

#endif
