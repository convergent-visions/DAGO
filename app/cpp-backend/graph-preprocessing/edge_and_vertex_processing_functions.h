#ifndef GRAPH_PREPROCESSING__EDGE_AND_VERTEX_PROCESSING_FUNCTIONS_H
#define GRAPH_PREPROCESSING__EDGE_AND_VERTEX_PROCESSING_FUNCTIONS_H

#include "../data-structures/Graph_Interface.h"
#include "../data-structures/Array_of_Arrays.h"

namespace graph_preprocessing {

using GraphInterface = data_structures::GraphInterface;
template <typename T> using ArrayOfArraysInterface = data_structures::ArrayOfArraysInterface<T>;
template <typename T> using ArrayOfArrays = data_structures::ArrayOfArrays<T>;
using Edge = std::pair<uint32_t, uint32_t>;

/// @brief Groups by level the edges that reach a vertex with more than one predecessor.
/// @details An edge is filed under the level of its tail. Every vertex the graph does not
///          skip has to have its level computed.
/// @throws std::runtime_error if a vertex has no level yet.
ArrayOfArrays<Edge> findDisputableEdgesPerLevel(const GraphInterface& graph);

/// @brief Groups the vertices the graph does not skip by their level.
/// @throws std::runtime_error if a vertex has no level yet.
ArrayOfArrays<uint32_t> findVerticesPerLevels(const GraphInterface& graph);

/// @brief Groups a subset of vertices by level, starting at the first level the subset uses.
/// @details Empty levels below the lowest occupied one are dropped, so group `0` holds the
///          vertices of that lowest level. Unlike the whole-graph version, this one does not
///          require levels to have been computed.
ArrayOfArrays<uint32_t> findVerticesPerLevels(
    const std::vector<uint32_t>& verticesSubset, const GraphInterface& graph
);

/// @brief Takes the edges whose both ends the graph still has enabled out of the container.
/// @details The entries that are taken are removed from `erodingDisputableEdgesPerLevel`,
///          which does not keep the order of the groups it is left with.
ArrayOfArrays<Edge> findEnabledDisputableEdgesFromErodingContainer(
    ArrayOfArraysInterface<Edge>& erodingDisputableEdgesPerLevel, 
    const GraphInterface& graph
);

/// @brief Takes the vertices the graph still has enabled out of the container.
/// @details The entries that are taken are removed from `erodingVerticesPerLevel`, which
///          does not keep the order of the groups it is left with.
ArrayOfArrays<uint32_t> findEnabledVerticesFromErodingContainer(
    ArrayOfArraysInterface<uint32_t>& erodingVerticesPerLevel, 
    const GraphInterface& graph
);

}

#endif
