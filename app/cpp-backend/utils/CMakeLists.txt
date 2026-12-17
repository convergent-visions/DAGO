# set(PREFIX ${CMAKE_CURRENT_SOURCE_DIR})

# Adding target sources
target_sources(
    EGVB PRIVATE
    traits.h
    signum.hpp
    Counting_Allocator.h
    input_generation_for_qap.cpp input_generation_for_qap.h
    arithmetic_ops_for_pair_overloads.hpp
)

# Exposing this directory to the include collection
target_include_directories(
    EGVB PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)