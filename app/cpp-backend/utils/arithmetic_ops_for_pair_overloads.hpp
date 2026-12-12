#ifndef UTILS__ARITHMETIC_OPS_FOR_PAIR_OVERLOADS_H
#define UTILS__ARITHMETIC_OPS_FOR_PAIR_OVERLOADS_H

#include <cmath>
#include <type_traits>
#include <utility>

namespace traits {

/// @brief Returns the Euclidean distance between two Cartesian points.
template <typename T>
std::enable_if_t<std::is_arithmetic_v<T>, T>
cartesian_distance(const std::pair<T, T>& firstPoint, const std::pair<T, T>& secondPoint) {
    const double deltaX = firstPoint.first - secondPoint.first;
    const double deltaY = firstPoint.second - secondPoint.second;
    return std::sqrt(deltaX * deltaX + deltaY * deltaY);
}

}

#endif
