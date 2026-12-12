#ifndef DATA_STRUCTURES__ONE_PAIR_FIELD_ARRAY_WRAPPER_H
#define DATA_STRUCTURES__ONE_PAIR_FIELD_ARRAY_WRAPPER_H

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

namespace data_structures {

/// @brief Provides indexed access to one field of each pair in a borrowed vector.
/// @details PairIndex selects the first (1) or second (2) field. The vector must outlive the view.
template <typename T, typename R, typename S, std::uint8_t PairIndex = 1>
class OnePairFieldArrayWrapper {

    static_assert(
        (PairIndex == 1 && std::is_same_v<T, R>) || (PairIndex == 2 && std::is_same_v<T, S>)
    );

public:

    /// @brief Adapts the underlying pair iterator for the selected field.
    class Iterator : public std::vector<std::pair<R, S>>::iterator {

        using BaseClass = typename std::vector<std::pair<R, S>>::iterator;

        Iterator() = delete;
        Iterator(const BaseClass& otherBaseClass) : BaseClass{otherBaseClass} {}
        Iterator(BaseClass&& otherBaseClass) : BaseClass{std::move(otherBaseClass)} {}
        
        Iterator& operator=(const BaseClass& otherBaseClass) {
            if (this == &otherBaseClass) return *this;
            BaseClass::operator=(otherBaseClass);
            return *this;
        }

        Iterator& operator=(BaseClass&& otherBaseClass) {
            if (this == &otherBaseClass) return *this;
            BaseClass::operator=(std::move(otherBaseClass));
            return *this;
        }

        template <uint8_t PI = PairIndex, std::enable_if_t<PI == 1, uint8_t> = 0>
        const R& operator*() const {
            return const_cast<Iterator&>(*this).operator*();
        } 

        template <uint8_t PI = PairIndex, std::enable_if_t<PI == 1, uint8_t> = 0>
        R& operator*() {
            return BaseClass::operator*().first;
        }

        template <uint8_t PI = PairIndex, std::enable_if_t<PI == 2, uint8_t> = 0>
        const S& operator*() const {
            return const_cast<Iterator&>(*this).operator*();
        }

        template <uint8_t PI = PairIndex, std::enable_if_t<PI == 2, uint8_t> = 0>
        S& operator*() {
            return BaseClass::operator*().second;
        }

    };

    /// @brief Borrows the vector that stores the pairs.
    OnePairFieldArrayWrapper(std::vector<std::pair<R, S>>& pairs)
        : m_pairs{pairs} {}

    /// @brief Returns the number of pairs in the borrowed vector.
    std::size_t size() const { return m_pairs.size(); }
    
    /// @brief Returns a read-only reference to the selected field at a valid index.
    const T& operator[](std::size_t index) const {
        const auto& pair = std::as_const(m_pairs)[index];
        if constexpr (PairIndex == 1) {
            return pair.first;
        } else {
            return pair.second;
        }
    }

    /// @brief Returns a writable reference to the selected field at a valid index.
    T& operator[](std::size_t index) {
        auto& pair = m_pairs[index];
        if constexpr (PairIndex == 1) {
            return pair.first;
        } else {
            return pair.second;
        }
    }

    /// @brief Returns the iterator at the start of the view.
    Iterator begin() { return Iterator(m_pairs.begin()); }

    /// @brief Returns the iterator one past the end of the view.
    Iterator end() { return Iterator(m_pairs.end()); }

private:

    std::vector<std::pair<R, S>>& m_pairs;

};

}

#endif
