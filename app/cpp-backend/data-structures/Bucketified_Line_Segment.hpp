#ifndef DATA_STRUCTURES__BUCKETIFIED_LINE_SEGMENT_H
#define DATA_STRUCTURES__BUCKETIFIED_LINE_SEGMENT_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <type_traits>
#include <unordered_set>
#include <vector>

#include "Sparse_Array.hpp"
#include "../utils/traits.h"

namespace data_structures {

using size_t = std::size_t;

/// @brief Indexes elements by bucket and reads their positions from a backing container.
template <typename T, typename LocationContainer, typename LocationContainerIndex>
class BucketifiedLineSegment {

    static_assert(
        utils::is_first_type_convertible_to_second_v<T, LocationContainerIndex>
        && utils::supports_element_finding_v<
            utils::extract_referenced_type_t<std::remove_pointer_t<LocationContainer>>,
            LocationContainerIndex
        >
        && utils::supports_square_bracket_assignment_v<
            utils::extract_referenced_type_t<std::remove_pointer_t<LocationContainer>>,
            LocationContainerIndex
        >
        && utils::does_square_bracket_assignment_return_A_v<
            utils::extract_referenced_type_t<std::remove_pointer_t<LocationContainer>>,
            LocationContainerIndex, double&
        >
    );

public:

    /// @brief Creates an index with a positive bucket count over the given bounds.
    BucketifiedLineSegment(double low, double high, size_t bucketCount, LocationContainer locationContainer)
        : m_low{low},
          m_high{high},
          m_bucketCount{bucketCount},
          m_bucketWidth{(high - low) / bucketCount},
          m_buckets{bucketCount, std::unordered_set<T>{}},
          m_locationContainer{locationContainer} {}

    /// @brief Registers an element in the bucket for the given position.
    /// @details The backing position is written for pointer and reference-wrapper storage.
    void emplaceNewElement(const T& element, double position) {
        size_t bucketIndex = findBucketIndexForPosition(position);
        m_buckets[bucketIndex].emplace(element);
        updatePosition(element, position);
    }

    /// @brief Updates an indexed element's bucket membership for the new position.
    /// @details The backing position is written for pointer and reference-wrapper storage.
    void moveElementToNewPosition(const T& element, double newPosition) {
        size_t currentBucketIndex = findCurrentBucketForElement(element);
        size_t newBucketIndex = findBucketIndexForPosition(newPosition);
        if (currentBucketIndex != newBucketIndex) {
            m_buckets[currentBucketIndex].erase(element);
            m_buckets[newBucketIndex].emplace(element);
        }
        updatePosition(element, newPosition);
    }

    /// @brief Moves an indexed element by a signed distance.
    void moveElementByDistance(const T& element, double distance) {
        moveElementToNewPosition(element, findCurrentPositionForElement(element) + distance);
    }

    /// @brief Erases an element from the bucket selected using its identifier as a position.
    void removeElement(const T& element) {
        size_t bucketIndex = findBucketIndexForPosition(element);
        m_buckets[bucketIndex].erase(element);
    }

    /// @brief Collects elements from the buckets covered by the query.
    /// @details The first bucket is filtered by the lower bound. The upper bound
    /// is checked only when the last bucket differs from the first.
    std::vector<T> getElementsBetween(double intervalBegin, double intervalEnd) const {
        size_t firstBucketIndex = findBucketIndexForPosition(intervalBegin);
        size_t lastBucketIndex = findBucketIndexForPosition(intervalEnd);
        std::vector<T> elementsInInterval;

        const auto& firstBucket = m_buckets[firstBucketIndex];
        for (const T& element : firstBucket) {
            if (findCurrentPositionForElement(element) >= intervalBegin) {
                elementsInInterval.emplace_back(element);
            }
        }

        for (size_t i = firstBucketIndex + 1; i < lastBucketIndex; ++i) {
            const auto& bucket = m_buckets[i];
            for (const T& element : bucket) {
                elementsInInterval.emplace_back(element);
            }
        }

        if (firstBucketIndex == lastBucketIndex) {
            return elementsInInterval;
        }

        const auto& lastBucket = m_buckets[lastBucketIndex];
        for (const T& element : lastBucket) {
            if (findCurrentPositionForElement(element) <= intervalEnd) {
                elementsInInterval.emplace_back(element);
            }
        }

        return elementsInInterval;
    }

private:

    /// @brief Maps a position to a bucket index using the current layout convention.
    size_t findBucketIndexForPosition(double position) const {
        if (position <= m_low) {
            return 0;
        }
        if (position >= m_high) {
            return m_bucketCount - 1;
        }

        const auto bucketIndex = static_cast<size_t>(std::floor(position / m_bucketWidth));
        return std::min(m_bucketCount - 1, bucketIndex);
    }

    /// @brief Reads the stored position for an element.
    double findCurrentPositionForElement(const T& element) const {
        if constexpr (std::is_pointer_v<LocationContainer>) {
            return m_locationContainer->operator[]((LocationContainerIndex) element);
        }
        if constexpr (utils::is_reference_wrapper_v<LocationContainer>) {
            return m_locationContainer.get()[(LocationContainerIndex) element];
        }
        if constexpr (utils::is_lvalue_reference_v<LocationContainer>) {
            return m_locationContainer[(LocationContainerIndex) element];
        }
    }

    /// @brief Returns the bucket corresponding to an element's stored position.
    size_t findCurrentBucketForElement(const T& element) const {
        return findBucketIndexForPosition(findCurrentPositionForElement(element));
    }

    /// @brief Writes the position when the storage or index type selects a write branch.
    void updatePosition(const T& element, double newPosition) {
        if constexpr (std::is_pointer_v<LocationContainer>) {
            (m_locationContainer->operator[]((LocationContainerIndex) element)) = newPosition;
        }
        if constexpr (utils::is_reference_wrapper_v<LocationContainer>) {
            (m_locationContainer.get()[(LocationContainerIndex) element]) = newPosition;
        }
        if constexpr (utils::is_lvalue_reference_v<LocationContainerIndex>) {
            m_locationContainer[(LocationContainerIndex) element] = newPosition;
        }
    }

    const double m_low;
    const double m_high;
    const size_t m_bucketCount;
    const double m_bucketWidth;

    SparseArray<std::unordered_set<T>> m_buckets;
    LocationContainer m_locationContainer;

};

}

#endif
