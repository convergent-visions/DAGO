#ifndef UTILS__SIGNUM_H
#define UTILS__SIGNUM_H

#include <cmath>

namespace utils {

/// @brief Anything this close to zero counts as zero, so a negligible force has no direction.
inline constexpr double EPS_FOR_SIGNUM = 1e-6;

/// @brief Returns -1, 0 or 1 for a value below, at or above zero.
/// @details A value within EPS_FOR_SIGNUM of zero counts as zero. A NaN counts as
///          positive, this being the branch it falls into; no caller passes one.
inline int signum(double value) {
    if (std::abs(value) < EPS_FOR_SIGNUM) return 0;
    return value < 0 ? -1 : 1;
}

}

#endif
