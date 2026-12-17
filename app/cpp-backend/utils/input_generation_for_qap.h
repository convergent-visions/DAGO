#ifndef UTILS__INPUT_GENERATION_FOR_QAP_H
#define UTILS__INPUT_GENERATION_FOR_QAP_H

#include <cstdint>
#include <utility>

#include "../data-structures/Coloured_Graph.h"
#include "../data-structures/Sparse_Matrix.h"
#include "../algorithms/Graph_Colourer.h"

namespace utils {

using ColouringHierarchyNode = algorithms::GraphColourer::ColourHierarchyNode;
template <typename T, bool Symmetric = true>
using SparseMatrix = data_structures::SparseMatrix<T, Symmetric, true>;

using ColouredGraph = data_structures::ColouredGraph;
// <F, FPrim>
using FMatricesForQAPTuple = std::pair<SparseMatrix<uint64_t, true>, SparseMatrix<uint64_t, false>>;

/// @brief Returns the largest colour identifier found in the subtree rooted at the given node.
uint32_t findMaxColourIndexInColourHierarchy(const ColouringHierarchyNode& colourNode);

/// @brief Builds the interaction matrices the external QAP solver orders the colour groups by.
/// @details F holds the interaction of two groups at the same level of the hierarchy, FPrim the
///          interaction of a group with the subtree of another one.
FMatricesForQAPTuple createFMatricesForColoursQAP(
    const ColouringHierarchyNode& rootColourNode, 
    const ColouredGraph& graph
);

}

#endif
