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

    /// @brief Creates an index over the given bounds.
    /// @warning A bucket count of zero leaves the structure unusable rather than rejecting it.
    ///          The caller builds such a segment for a level with no vertices and then never
    ///          touches it.
    BucketifiedLineSegment(double low, double high, size_t bucketCount, LocationContainer locationContainer)
        : m_low{low},
          m_high{high},
          m_bucketCount{bucketCount},
          m_bucketWidth{(high - low) / bucketCount},
          m_buckets{bucketCount, std::unordered_set<T>{}},
          m_locationContainer{locationContainer} {}

    /// @brief Updates an indexed element's bucket membership for the new position.
    void moveElementToNewPosition(const T& element, double newPosition) {
        const size_t currentBucketIndex = findCurrentBucketForElement(element);
        const size_t newBucketIndex = findBucketIndexForPosition(newPosition);
        if (currentBucketIndex != newBucketIndex) {
            m_buckets[currentBucketIndex].erase(element);
            m_buckets[newBucketIndex].emplace(element);
        }
        updatePosition(element, newPosition);
    }

    /// @brief Collects elements from the buckets covered by the query.
    /// @details The first bucket is filtered by the lower bound. The upper bound
    /// is checked only when the last bucket differs from the first.
    std::vector<T> getElementsBetween(double intervalBegin, double intervalEnd) const {
        const size_t firstBucketIndex = findBucketIndexForPosition(intervalBegin);
        const size_t lastBucketIndex = findBucketIndexForPosition(intervalEnd);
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

    /// @brief Maps a position to a bucket index.
    /// @warning The division does not subtract `m_low`, so for a segment that does not start at
    ///          zero the buckets are not the even split the bounds suggest. Every lookup uses the
    ///          same mapping, so the index stays consistent with itself; correcting it would move
    ///          vertices between buckets and change the layout.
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
        if constexpr (std::is_lvalue_reference_v<LocationContainer>) {
            return m_locationContainer[(LocationContainerIndex) element];
        }
    }

    /// @brief Returns the bucket corresponding to an element's stored position.
    size_t findCurrentBucketForElement(const T& element) const {
        return findBucketIndexForPosition(findCurrentPositionForElement(element));
    }

    /// @brief Writes the position back into the backing container.
    /// @warning The third branch tests `LocationContainerIndex` where the read path tests
    ///          `LocationContainer`. For the one instantiation in use - an lvalue reference to the
    ///          position wrapper, indexed by `size_t` - no branch is taken and nothing is written;
    ///          the solver writes the position itself. Correcting the condition would add a second
    ///          write and change the layout.
    void updatePosition(const T& element, double newPosition) {
        if constexpr (std::is_pointer_v<LocationContainer>) {
            (m_locationContainer->operator[]((LocationContainerIndex) element)) = newPosition;
        }
        if constexpr (utils::is_reference_wrapper_v<LocationContainer>) {
            (m_locationContainer.get()[(LocationContainerIndex) element]) = newPosition;
        }
        if constexpr (std::is_lvalue_reference_v<LocationContainerIndex>) {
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
