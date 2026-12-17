#include "input_generation_for_qap.h"

#include <algorithm>

namespace utils {

namespace {

/// @brief Counts, per pair of colours, the edges that join a vertex of one colour to the other.
SparseMatrix<uint64_t, true> countEdgesBetweenColours(
    const ColouredGraph& graph, uint32_t maxColourIndex
) {
    SparseMatrix<uint64_t, true> interColourNR(maxColourIndex + 1);

    const uint32_t vertexCount = graph.getVertexCount();
    for (uint32_t uIndex = 0; uIndex < vertexCount; ++uIndex) {
        if (data_structures::shouldSkipVertex(graph, uIndex)) continue;
        const uint32_t uColour = graph.getVertexColour(uIndex);
        for (const uint32_t vIndex : graph.N(uIndex)) {
            interColourNR.at(uColour, graph.getVertexColour(vIndex)) += 1;
        }
    }

    return interColourNR;
}

/// @brief Returns the interaction of a group with a whole subtree, memoised in FPrim.
uint64_t fillFPrimMatrixCell(
    const ColouringHierarchyNode& nrNode, const ColouringHierarchyNode& rNode, 
    const SparseMatrix<uint64_t, true>& interColourNR, 
    SparseMatrix<uint64_t, false>& FPrim
) {
    const uint32_t cnr = nrNode.colour;
    const uint32_t cr = rNode.colour;
    if (FPrim.hasDataAt(cnr, cr)) {
        return FPrim.at(cnr, cr);
    }

    uint64_t fnrr = 0;
    for (const auto& rNodeChildPtr : rNode.childrenPtrs) {
        fnrr += fillFPrimMatrixCell(nrNode, *rNodeChildPtr, interColourNR, FPrim);
    }

    fnrr += interColourNR.dataAtOr(cnr, cr, 0);
    FPrim.at(cnr, cr) = fnrr;
    return fnrr;
}

/// @brief Returns the interaction of two groups of the same level, memoised in F.
/// @details The cells of all descending pairs are filled first, so that every recursive step
///          reads a value that is already known.
uint64_t fillFMatrixCell(
    const ColouringHierarchyNode& xNode, const ColouringHierarchyNode& yNode, 
    const SparseMatrix<uint64_t, true>& interColourNR, 
    SparseMatrix<uint64_t, true>& F, 
    SparseMatrix<uint64_t, false>& FPrim
) {
    const uint32_t cx = xNode.colour;
    const uint32_t cy = yNode.colour;
    if (F.hasDataAt(cx, cy)) {
        return F.at(cx, cy);
    }

    for (const auto* node : {&xNode, &yNode}) {
        const size_t childCount = node->childrenPtrs.size();
        for (size_t i = 0; i < childCount; ++i) {
            for (size_t j = i + 1; j < childCount; ++j) {
                fillFMatrixCell(
                    *node->childrenPtrs[i], *node->childrenPtrs[j], interColourNR, F, FPrim
                );
            }
        }
    }

    uint64_t fxy = 0;
    for (const auto& xNodeChild : xNode.childrenPtrs) {
        for (const auto& yNodeChild : yNode.childrenPtrs) {
            fxy += fillFMatrixCell(*xNodeChild, *yNodeChild, interColourNR, F, FPrim);
        }
    }

    for (const auto& xNodeChild : xNode.childrenPtrs) {
        fxy += fillFPrimMatrixCell(yNode, *xNodeChild, interColourNR, FPrim);
    }

    for (const auto& yNodeChild : yNode.childrenPtrs) {
        fxy += fillFPrimMatrixCell(xNode, *yNodeChild, interColourNR, FPrim);
    }

    fxy += interColourNR.dataAtOr(cx, cy, 0);
    F.at(cx, cy) = fxy;
    return fxy;
}

}

uint32_t findMaxColourIndexInColourHierarchy(const ColouringHierarchyNode& colourNode) {
    uint32_t maxColourIndexInSubtree = colourNode.colour;
    for (const auto& childColourNodePtr : colourNode.childrenPtrs) {
        maxColourIndexInSubtree = std::max(
            maxColourIndexInSubtree, 
            findMaxColourIndexInColourHierarchy(*childColourNodePtr)
        );
    }
    return maxColourIndexInSubtree;
}


FMatricesForQAPTuple createFMatricesForColoursQAP(
    const ColouringHierarchyNode& rootColourNode, const ColouredGraph& graph
) {
    const uint32_t maxColourIndex = findMaxColourIndexInColourHierarchy(rootColourNode);
    const SparseMatrix<uint64_t, true> interColourNR = countEdgesBetweenColours(
        graph, maxColourIndex
    );

    SparseMatrix<uint64_t, true> F(maxColourIndex + 1);
    SparseMatrix<uint64_t, false> FPrim(maxColourIndex + 1);

    const size_t groupCount = rootColourNode.childrenPtrs.size();
    for (size_t i = 0; i < groupCount; ++i) {
        for (size_t j = i + 1; j < groupCount; ++j) {
            fillFMatrixCell(
                *rootColourNode.childrenPtrs[i], *rootColourNode.childrenPtrs[j], 
                interColourNR, F, FPrim
            );
        }
    }

    return {std::move(F), std::move(FPrim)};
}

}
