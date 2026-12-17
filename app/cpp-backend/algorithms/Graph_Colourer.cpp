#include "Graph_Colourer.h"

#include "../logging/boost_logging.hpp"

namespace algorithms {

using Severity = logging::layout_service_severity_level;

/// @brief Returns the " with id = X" log fragment, or an empty string when no id is set.
static std::string logGraphIdFragment(const std::optional<std::string>& optLogGraphId) {
    return optLogGraphId.has_value() ? (" with id = " + optLogGraphId.value()) : "";
}


/// @brief Keeps a single colour highlighted for as long as the guard lives.
/// @details Highlighting was turned off by hand at each exit before, which an
///          exception thrown in between would have skipped.
class ColourHighlightScope {
public:
    ColourHighlightScope(data_structures::ColouredGraph& graph, uint32_t colour) : m_graph{graph} {
        m_graph.highlightColour(colour);
    }
    ~ColourHighlightScope() { m_graph.disableColourHighlighting(); }

    ColourHighlightScope(const ColourHighlightScope&) = delete;
    ColourHighlightScope& operator=(const ColourHighlightScope&) = delete;
    ColourHighlightScope(ColourHighlightScope&&) = delete;
    ColourHighlightScope& operator=(ColourHighlightScope&&) = delete;

private:
    data_structures::ColouredGraph& m_graph;
};


GraphColourer::ColourHierarchyNode& GraphColourer::ColourHierarchyNode::operator=(
    GraphColourer::ColourHierarchyNode&& otherColourHierarchyNode
) {
    if (this == &otherColourHierarchyNode) return *this;
    if (parent != otherColourHierarchyNode.parent) {
        throw std::runtime_error{
            "Colour Hierarchy Node move assignment error: move assignment valid only if parents match"
        };
    }

    colour = otherColourHierarchyNode.colour;
    childrenPtrs = std::move(otherColourHierarchyNode.childrenPtrs);
    verticesOfColour = std::move(otherColourHierarchyNode.verticesOfColour);
    depth = otherColourHierarchyNode.depth;
    return *this;
}


std::pair<ColouredGraph, std::unique_ptr<GraphColourer::ColourHierarchyNode>> GraphColourer::assignColoursToGraph(
    const GraphInterface& graph, bool recursiveColouring, uint32_t maxRecursion, bool forceRecomputation
) {
    
    m_graph = &graph;
    computeDisputableEdgesPerLevel(forceRecomputation);
    computeVerticesPerLevel(forceRecomputation);

    if (logging::isLoggingEnabled(Severity::trace)) {
        const uint32_t numberOfLevels = m_verticesPerLevel->getNumberOfNestedArrays();
        std::string verticesPerLevelString;
        for (uint32_t level=0; level<numberOfLevels; ++level) {
            verticesPerLevelString += "Level: " + std::to_string(level) + ": ";
            auto verticesAtLevel = m_verticesPerLevel->getNestedArrayView(level);
            for (auto uIndex : verticesAtLevel) {
                verticesPerLevelString += std::to_string(uIndex) + " ";
            }
            verticesPerLevelString += "\n";
        }

        logging::log_trace(
            "Vertices per level for graph" +
            (m_optLogGraphId.has_value() ? " with id = " + m_optLogGraphId.value() : "") + ":\n"
            + verticesPerLevelString
        );
    }

    logging::log_trace(
        "Determining the starting colouring level for graph"
        + logGraphIdFragment(m_optLogGraphId) + "..."
    );
    const auto [startingLevelValid, startingLevel] = determineTheStartingLevel(
        m_algorithmParams, *(m_verticesPerLevel), *(m_disputableEdgesPerLevel)
    );

    if (!startingLevelValid) {
        return {
            ColouredGraph(const_cast<GraphInterface&>(graph), GraphInterface::GraphImplCopyingMode::SHALLOW_COPY), 
            std::make_unique<ColourHierarchyNode>()
        };
    }
    logging::log_debug(
        "The starting colouring level for graph "
        + (m_optLogGraphId.has_value() ? ("with id = " + m_optLogGraphId.value() + " ") : " ") 
        + "is " + std::to_string(startingLevel) + "."
    );
    PartiallyDisabledGraph graphCutOffAtL = createPartiallyDisabledGraphCutOffAtL(
        const_cast<GraphInterface&>(*m_graph), *(m_verticesPerLevel), startingLevel
    );
    m_graph = &graphCutOffAtL;
    m_maxCurrentColourIndex = 0;
    std::vector<uint32_t> vertexColours(graph.getVertexCount(), 0);
    ColourAcquireFunctionT colourAcquireFunction = ColourAcquireFunctionT(
        [this](uint32_t numberOfNewColours) -> uint32_t {
            // TODO: in concurrent version: lock the mutex.
            uint32_t returnedColour = this->m_maxCurrentColourIndex+1;
            this->m_maxCurrentColourIndex += numberOfNewColours;
            logging::log_debug(
                "Graph "
                + (m_optLogGraphId.has_value() ? ("with id = " + m_optLogGraphId.value() + " ") : " ") 
                + "will have " + std::to_string(m_maxCurrentColourIndex) + "." 
            );
            ++m_greedyColouringApplyCalls;
            // TODO: in concurrent version: free the mutex.
            return returnedColour;
        }
    );

    uint32_t minC, maxC;
    logging::log_trace(
        "Applying intial greedy colouring for graph"
        + logGraphIdFragment(m_optLogGraphId)
        + "..." 
    );
    std::tie(minC, maxC) = applyGreedyColouring(
        const_cast<GraphInterface&>(*m_graph), 
        m_algorithmParams,
        *(m_verticesPerLevel), 
        startingLevel, vertexColours, 
        std::forward<ColourAcquireFunctionT>(colourAcquireFunction)
    );
    logging::log_info(
        "Applied greedy colouring for graph"
        + logGraphIdFragment(m_optLogGraphId)
        + "." 
    );
    
    ColouredGraph colouredGraph = ColouredGraph(
        const_cast<GraphInterface&>(graph), GraphInterface::GraphImplCopyingMode::SHALLOW_COPY
    );
    size_t n = vertexColours.size();
    for (uint32_t uIndex=0; uIndex<n; ++uIndex) {
        colouredGraph.setVertexColour(uIndex, vertexColours[uIndex]);
    }

    size_t numberOfColoursM1 = maxC - minC;
    std::unique_ptr<ColourHierarchyNode> colourHierarchyRootPtr = std::make_unique<ColourHierarchyNode>();
    colourHierarchyRootPtr->childrenPtrs.reserve(numberOfColoursM1);
    uint32_t c = minC;
    for (uint32_t i=0; i<=numberOfColoursM1; ++i) {
        colourHierarchyRootPtr->addChild(c++);
    }

    bool skipRecursiveColouring = false;
    if (!recursiveColouring || --maxRecursion == 0) {
        skipRecursiveColouring = true;
    }

    if (!skipRecursiveColouring) {
        // Warning: Here the algorithm will 'break' vertices per levels and disputable edges per level. This 'distruction' will later be reverted.

        logging::log_trace(
            "Performing first stage recursive colouring for graph"
            + logGraphIdFragment(m_optLogGraphId)
            + "..." 
        );

        std::unique_ptr<ArrayOfArraysInterface<uint32_t>> verticesPerLevel = std::move(m_verticesPerLevel);
        std::unique_ptr<ArrayOfArraysInterface<Edge>> disputableEdgesPerLevel = std::move(m_disputableEdgesPerLevel);

        std::vector<size_t> verticesPerLevelArrSizes;
        std::vector<size_t> disputableEdgesPerLevelArrSizes;

        n = verticesPerLevel->getNumberOfNestedArrays();
        verticesPerLevelArrSizes.reserve(n);
        for (size_t i=0; i<n; ++i) {
            verticesPerLevelArrSizes.emplace_back(verticesPerLevel->getSizeOfArr(i));
        }

        n = disputableEdgesPerLevel->getNumberOfNestedArrays();
        disputableEdgesPerLevelArrSizes.reserve(n);
        for (size_t i=0; i<n; ++i) {
            disputableEdgesPerLevelArrSizes.emplace_back(disputableEdgesPerLevel->getSizeOfArr(i));
        }

        c = minC;
        for (uint32_t i=0; i<=numberOfColoursM1; ++i) {
            colouredGraph.highlightColour(c);
            ArrayOfArrays<uint32_t> verticesPerLevelInC =
                graph_preprocessing::findEnabledVerticesFromErodingContainer(
                    *verticesPerLevel, colouredGraph
                );
            ArrayOfArrays<Edge> disputableEdgesPerLevelInC =
                graph_preprocessing::findEnabledDisputableEdgesFromErodingContainer(
                    *disputableEdgesPerLevel, colouredGraph
                );
            colouredGraph.disableColourHighlighting();

            buildColourHierarchyRecursivelyRootedAtColour(
                colouredGraph, m_algorithmParams, 
                verticesPerLevelInC, 
                disputableEdgesPerLevelInC,
                *colourHierarchyRootPtr->childrenPtrs[i], 
                vertexColours, 
                maxRecursion,
                std::forward<ColourAcquireFunctionT>(colourAcquireFunction)
            );
            ++c;

        }

        // Fixing `m_verticesPerLevel` and `m_disputableEdgesPerLevel`
        n = verticesPerLevelArrSizes.size();
        for (size_t i=0; i<n; ++i) {
            verticesPerLevel->resize(i, verticesPerLevelArrSizes[i]);
        }

        n = disputableEdgesPerLevelArrSizes.size();
        for (size_t i=0; i<n; ++i) {
            disputableEdgesPerLevel->resize(i, disputableEdgesPerLevelArrSizes[i]);
        }

        logging::log_trace(
            "Fixed up vertices per level and disputable per edges collections for graph"
            + logGraphIdFragment(m_optLogGraphId)
            + "..." 
        );

        logging::log_debug(
            "Performed first stage recursive colouring for graph"
            + logGraphIdFragment(m_optLogGraphId)
            + "." 
        );
    }

    std::vector<ColourHierarchyNode*> colourHierarchyNodes(m_maxCurrentColourIndex+1);
    // colourHierarchyNodes.reserve(m_maxCurrentColourIndex+1);
    fillColourHierarchyNodesVector(
        *colourHierarchyRootPtr, 
        colourHierarchyNodes
    );

    n = colouredGraph.getVertexCount();
    for (uint32_t uIndex=0; uIndex<n; ++uIndex) {
        // Do not know if should skip them or assign them 0, i.e. no colour.
        if (data_structures::shouldSkipVertex(colouredGraph, uIndex)) continue; 
        colourHierarchyNodes[colouredGraph.getVertexColour(uIndex)]->verticesOfColour.emplace_back(uIndex);
    }

    return {colouredGraph, std::move(colourHierarchyRootPtr)};
}    


std::pair<bool, uint32_t> GraphColourer::determineTheStartingLevel(
    const AlgorithmParams& algorithmParams, 
    const ArrayOfArraysInterface<uint32_t>& verticesPerLevel,
    const ArrayOfArraysInterface<Edge>& disputableEdgesPerLevel
) {

    size_t n = verticesPerLevel.getNumberOfNestedArrays() - 1;
    size_t level = 0; 
    uint32_t cumVerticesAtLevelCount = 0;
    uint64_t cumDisputableEdgesAtLevelCount = 0;
    // Skipping the intial ones with no vertices
    while (level < n && verticesPerLevel.getSizeOfArr(level) == 0) {
        ++level;
    }
    size_t levelSkipOffset = level;
    
    // TODO: Fix - skipped the root and there was a sufficiently high number of 
    // vertices on level 1, but because of line after the loop level 1 becomes indexed 0
    // and is skipped, thus the error appears
    while (level < n && verticesPerLevel.getSizeOfArr(level) <= 1) {
        cumVerticesAtLevelCount += verticesPerLevel.getSizeOfArr(level);
        cumDisputableEdgesAtLevelCount += disputableEdgesPerLevel.getSizeOfArr(level);
        ++level;
    }

    while (level < n) {
        uint32_t numberOfVerticesAtLevel = verticesPerLevel.getSizeOfArr(level);
        cumVerticesAtLevelCount += numberOfVerticesAtLevel;
        cumDisputableEdgesAtLevelCount += disputableEdgesPerLevel.getSizeOfArr(level);
        if (numberOfVerticesAtLevel >= algorithmParams.minNumberOfVerticesAtStartingLevel
            && algorithmParams.startingLevelFunction(
            level - levelSkipOffset, cumDisputableEdgesAtLevelCount, cumVerticesAtLevelCount
        )) break;
        ++level;
    }

    return {level < n, level};
}


PartiallyDisabledGraph GraphColourer::createPartiallyDisabledGraphCutOffAtL(
    GraphInterface& graph, const ArrayOfArraysInterface<uint32_t>& verticesPerLevel, uint32_t cutOffLevel
) {
    
    PartiallyDisabledGraph pdGraphWithFirstLLevelsDisabled(
        graph, GraphInterface::GraphImplCopyingMode::SHALLOW_COPY
    );
    for (uint32_t level=0; level<cutOffLevel; ++level) {
        const auto& indicesOfVerticesAtLevel = const_cast<ArrayOfArraysInterface<uint32_t>&>(
            verticesPerLevel
        ).getNestedArrayView(level);
        size_t n = indicesOfVerticesAtLevel.size();
        for (uint32_t vIndex=0; vIndex<n; ++vIndex) {
            pdGraphWithFirstLLevelsDisabled.disableVertex(indicesOfVerticesAtLevel[vIndex]);
        }
    }

    return pdGraphWithFirstLLevelsDisabled;
}


std::pair<uint32_t, uint32_t> GraphColourer::seedStartingLevelColours(
    NestedArrayView<uint32_t>& startingLevelVertices,
    ColourAcquireFunctionT& colourAcquirerFunction,
    std::vector<uint32_t>& vertexColours
) {
    const size_t startingLevelSize = startingLevelVertices.size();
    uint32_t colour = colourAcquirerFunction(startingLevelSize);
    const uint32_t minColour = colour;
    for (size_t i = 0; i < startingLevelSize; ++i) {
        vertexColours[startingLevelVertices[i]] = colour++;
    }
    return {minColour, colour - 1};
}


void GraphColourer::repairColoursOutsideRange(
    GraphInterface& graph,
    ArrayOfArraysInterface<uint32_t>& verticesPerLevel,
    uint32_t startingLevel, uint32_t minColour, uint32_t maxColour,
    std::vector<uint32_t>& vertexColours
) {
    const size_t levelCount = verticesPerLevel.getNumberOfNestedArrays();
    for (uint32_t k = startingLevel; k < levelCount; ++k) {
        NestedArrayView<uint32_t> verticesAtK = verticesPerLevel.getNestedArrayView(k);
        const size_t levelSize = verticesAtK.size();
        for (size_t i = 0; i < levelSize; ++i) {
            const uint32_t uIndex = verticesAtK[i];
            const uint32_t uColour = vertexColours[uIndex];
            if (uColour >= minColour && uColour <= maxColour) continue;

            // Left inside the loop on purpose: a map reused across vertices keeps the
            // bucket count of its largest fill, which reorders iteration and so changes
            // which colour wins a tie below.
            std::unordered_map<uint32_t, uint32_t> adjacentColourCounts;
            // Both passes read the forward neighbourhood; see the header warning.
            for (const uint32_t vIndex : graph.N(uIndex)) {
                const uint32_t vColour = vertexColours[vIndex];
                // Never true; see the header warning.
                if (vColour < minColour && vColour > maxColour) continue;
                ++adjacentColourCounts[vColour];
            }
            for (const uint32_t wIndex : graph.N(uIndex)) {
                const uint32_t wColour = vertexColours[wIndex];
                // Never true; see the header warning.
                if (wColour < minColour && wColour > maxColour) continue;
                ++adjacentColourCounts[wColour];
            }

            int64_t bestColour{-1};
            int64_t bestColourScore{-1};
            for (const auto& [adjacentColour, adjacentCount] : adjacentColourCounts) {
                if (static_cast<int64_t>(adjacentCount) <= bestColourScore) continue;
                bestColour = adjacentColour;
                bestColourScore = adjacentCount;
            }

            // TODO: Change it to become `minC` / `maxC` depending on interspring
            // TODO: On second thoughts it probably doesn't matter.
            vertexColours[uIndex] = (bestColour == -1)
                ? minColour
                : static_cast<uint32_t>(bestColour);
        }
    }
}


void GraphColourer::collectLevelAndSendOffers(
    GraphInterface& graph, ArrayOfArraysInterface<uint32_t>& verticesPerLevel, size_t k,
    uint32_t minColour, uint32_t maxColour,
    const std::optional<int64_t>& optNativeColour,
    GreedyColouringBuffers& buffers, const std::vector<uint32_t>& vertexColours
) {
    buffers.levelVertices.clear();
    buffers.offeredVertices.clear();
    NestedArrayView<uint32_t> verticesAtKIndices = verticesPerLevel.getNestedArrayView(k);
    buffers.levelVertices.clear();
    buffers.offeredVertices.clear();
    size_t nk = verticesAtKIndices.size();
    for (size_t i=0; i<nk; ++i) {
        uint32_t uIndex = verticesAtKIndices[i];
        buffers.levelVertices.emplace_back(uIndex);
        buffers.vertexMailboxes[uIndex].resetForPing(k);
    }

    for (size_t i=0; i<nk; ++i) {
        uint32_t uIndex = verticesAtKIndices[i];
        for (const uint32_t vIndex : graph.N(uIndex)) {
            if (optNativeColour.has_value() &&
                optNativeColour.value() != static_cast<ColouredGraph&>(graph).getVertexColour(vIndex)) {
                
                continue;
            }
            if (buffers.vertexMailboxes[vIndex].lastPing != k) {
                buffers.offeredVertices.emplace_back(vIndex);
                buffers.vertexMailboxes[vIndex].resetForPing(k);
            }
            instantlyRerouteOfferPacketsToPreds(
                graph, minColour, maxColour, vIndex, uIndex, k, 
                buffers.vertexMailboxes, vertexColours, buffers.levelVertices
            );
        }
    }

}


void GraphColourer::assignColoursByMajorityOffer(
    GreedyColouringBuffers& buffers, std::vector<uint32_t>& vertexColours, bool traceVvEnabled
) const {
    std::string offerSummaryStr;
    for (const uint32_t vIndex : buffers.offeredVertices) {
        buffers.offerCounts.clear();
        offerSummaryStr.clear();
        for (const uint32_t uIndex : buffers.vertexMailboxes[vIndex].receivedOfferPackets) {
            // uint64_t{} == 0, so an explicit zero initialisation is not needed
            const uint32_t offeredColour = vertexColours[uIndex];
            ++buffers.offerCounts[offeredColour];
            if (!traceVvEnabled) continue;
        
            if (!offerSummaryStr.empty()) {
                offerSummaryStr += ", "; 
            }
            offerSummaryStr += "(" + std::to_string(uIndex) + ", c=" + std::to_string(offeredColour) + " )";
        }

        logging::log_trace_vv([&] {
            return
                "Vertex offer summary map for v = " + std::to_string(vIndex) +
                ": " + offerSummaryStr + ".";
        });

        uint32_t chosenColour = 0;
        uint64_t bestOfferCount = 0;
        for (const auto& [offeredColour, offerCount] : buffers.offerCounts) {
            if (offerCount <= bestOfferCount) continue;
            chosenColour = offeredColour;
            bestOfferCount = offerCount;
        }

        logging::log_trace_v([&] {
            return
                "Chosen colour for v = " + std::to_string(vIndex) +
                ": " + std::to_string(chosenColour) + ".";
        });

        vertexColours[vIndex] = chosenColour;
    }
}


void GraphColourer::buildMergeSets(
    const AlgorithmParams& algorithmParams, size_t k, GreedyColouringBuffers& buffers
) {
    for (const uint32_t uIndex : buffers.levelVertices) {
        buffers.mergeSetsPointers[uIndex] = std::make_shared<std::unordered_set<uint32_t>>(
            std::initializer_list<uint32_t>{uIndex}
        );
    }
    
    for (const uint32_t uIndex : buffers.levelVertices) {
        buffers.offerCounts.clear();
        for (const uint32_t vIndex : buffers.vertexMailboxes[uIndex].receivedOfferPackets) {
            ++buffers.offerCounts[vIndex];
        }

        for (const auto& [vIndex, vCount] : buffers.offerCounts) {
            if (!algorithmParams.shouldMergeFunction(k, vCount)) continue;
            auto& setUPtr = buffers.mergeSetsPointers[uIndex];
            auto& setVPtr = buffers.mergeSetsPointers[vIndex];
            if (setUPtr != setVPtr) {
                if (setVPtr->size() <= setUPtr->size()) {
                    for (const uint32_t xIndex : *setVPtr) setUPtr->emplace(xIndex);
                    setVPtr = setUPtr;
                } else {
                    for (const uint32_t xIndex : *setUPtr) setVPtr->emplace(xIndex);
                    setUPtr = setVPtr;
                }
            }
        }
    }

}


void GraphColourer::recolourMergedSets(
    GraphInterface& graph, size_t k, GreedyColouringBuffers& buffers,
    std::vector<uint32_t>& vertexColours, bool traceEnabled
) const {
    for (const uint32_t uIndex : buffers.levelVertices) {
        auto& setU = *buffers.mergeSetsPointers[uIndex];
        if (setU.size() <= 1) continue; 
        buffers.candidateColours.clear();
        for (const uint32_t vIndex : setU) {
            buffers.candidateColours.emplace(vertexColours[vIndex]);
        }

        if (buffers.candidateColours.size() == 1) continue;
        buffers.verticesBelowSet.clear();
        std::string setUStr;
        std::string VmuStr;
        if (traceEnabled) {
            setUStr = "{";
            VmuStr = "{";
        }

        for (const uint32_t xIndex : setU) {
            for (const uint32_t vIndex : graph.N(xIndex)) {
                auto& mailboxV = buffers.vertexMailboxes[vIndex];
                if (mailboxV.lastPing != k || graph.getVertex(vIndex).level <= k) continue;
                if (mailboxV.lastPing != -1) {
                    mailboxV.lastPing = -1; 
                    buffers.verticesBelowSet.emplace_back(vIndex);
                }
            }

            if (!traceEnabled) continue;
            if (setUStr.size() > 1) {
                setUStr += ", ";
            }
            setUStr += std::to_string(xIndex);
        }
        if (traceEnabled) setUStr += "}";

        // Resetting -1 pings
        for (const uint32_t xIndex : setU) {
            for (const uint32_t vIndex : graph.N(xIndex)) {
                auto& mailboxV = buffers.vertexMailboxes[vIndex];
                if (mailboxV.lastPing != -1 || graph.getVertex(vIndex).level <= k) continue;
                mailboxV.lastPing = k; 
            }
        }

        uint32_t bestColour = 0;
        uint64_t baseScore = calculateSimpleScoreForColouring<std::vector<uint32_t>>(graph, &buffers.verticesBelowSet, vertexColours);
        baseScore += calculateSimpleScoreForColouring<std::unordered_set<uint32_t>>(graph, &setU, vertexColours);
        uint64_t bestScore = baseScore;

        std::vector<std::pair<uint32_t, uint32_t>> baseColouring;
        baseColouring.reserve(setU.size() + buffers.verticesBelowSet.size());
        std::string baseColouringStr;
        if (traceEnabled) baseColouringStr = "[";

        for (const uint32_t xIndex : setU) {
            baseColouring.emplace_back(xIndex, vertexColours[xIndex]);
            if (!traceEnabled) continue;
            baseColouringStr += "{" + std::to_string(xIndex) + ": " + std::to_string(vertexColours[xIndex]) + "} ";
        }
        for (const uint32_t vIndex : buffers.verticesBelowSet) {
            baseColouring.emplace_back(vIndex, vertexColours[vIndex]);
            if (!traceEnabled) continue;
            if (VmuStr.size() > 1) {
                VmuStr += ", ";
            }
            VmuStr += std::to_string(vIndex);
            baseColouringStr += "{" + std::to_string(vIndex) + ": " + std::to_string(vertexColours[vIndex]) + "} ";
        }

        if (traceEnabled) {
            VmuStr += "}";
            baseColouringStr += "]";
            logging::log_trace(
                "Attempting recolouring for setU = " + setUStr + ", Vmu = " +
                VmuStr + ", colouring = " + baseColouringStr + "."
            );
        }

        for (const uint32_t candidateColour : buffers.candidateColours) {
            for (const uint32_t xIndex : setU) vertexColours[xIndex] = candidateColour;
            applyBestColouring<std::vector<uint32_t>>(graph, candidateColour, buffers.verticesBelowSet, vertexColours);
            uint64_t score = 0;
            score += calculateSimpleScoreForColouring<std::vector<uint32_t>>(graph, &buffers.verticesBelowSet, vertexColours);
            score += calculateSimpleScoreForColouring<std::unordered_set<uint32_t>>(graph, &setU, vertexColours);
            if (score < bestScore) {
                bestScore = score;
                bestColour = candidateColour;
            }
            // rollback colours
            for (const auto& [xIndex, xColour] : baseColouring) {
                vertexColours[xIndex] = xColour;
            }
        }

        if (bestColour != 0) {
            for (const uint32_t xIndex : setU) vertexColours[xIndex] = bestColour;
            applyBestColouring<std::vector<uint32_t>>(graph, bestColour, buffers.verticesBelowSet, vertexColours);
        }
    }

}


std::pair<uint32_t, uint32_t> GraphColourer::applyGreedyColouring(
    GraphInterface& graph, 
    const AlgorithmParams& algorithmParams, 
    ArrayOfArraysInterface<uint32_t>& verticesPerLevel, 
    // ArrayOfArraysInterface<Edge>& disputableEdgesPerLevel,
    uint32_t startingLevel, 
    std::vector<uint32_t>& vertexColours,
    ColourAcquireFunctionT&& colourAcquirerFunction, 
    std::optional<int64_t> optNativeColour
) {
    
    // TODO: Determine if we should allow a colour to have vertices lower than its child colours
    NestedArrayView<uint32_t> startingLevelVertices = verticesPerLevel.getNestedArrayView(startingLevel);
    const auto [minC, maxC] = seedStartingLevelColours(
        startingLevelVertices, colourAcquirerFunction, vertexColours
    );

    logging::log_debug(
        "Greedy colouring appliance initiated for graph"
        + logGraphIdFragment(m_optLogGraphId)
        + " at level " + std::to_string(startingLevel) 
        + " (call number " 
        + std::to_string(m_greedyColouringApplyCalls) + ")."
    );

    const size_t vertexCount = graph.getVertexCount();
    GreedyColouringBuffers buffers{};
    buffers.vertexMailboxes.assign(vertexCount, ColouringStageMailbox{});
    // TODO: come up with a better way of merge set management than shared pointers.
    // Could implement Union/Find.
    buffers.mergeSetsPointers.assign(vertexCount, nullptr);

    const bool traceVvEnabled = logging::isLoggingEnabled(Severity::trace_vv);
    const bool traceEnabled = logging::isLoggingEnabled(Severity::trace);

    const size_t levelCount = verticesPerLevel.getNumberOfNestedArrays();
    for (size_t k=startingLevel; k<levelCount; ++k) {
        collectLevelAndSendOffers(
            graph, verticesPerLevel, k, minC, maxC, optNativeColour, buffers, vertexColours
        );
        assignColoursByMajorityOffer(buffers, vertexColours, traceVvEnabled);
        logging::log_trace([&] {
            return
                "Graph"
                + logGraphIdFragment(m_optLogGraphId)
                + " has just had its colours computed for k = " + std::to_string(k)
                + " (intial greedy assignment, call number "
                + std::to_string(m_greedyColouringApplyCalls) + ").";
        });

        buildMergeSets(algorithmParams, k, buffers);
        recolourMergedSets(graph, k, buffers, vertexColours, traceEnabled);
        logging::log_trace([&] {
            return
                "Graph"
                + logGraphIdFragment(m_optLogGraphId)
                + " has just had its colours computed for k = " + std::to_string(k)
                + " (local colour fix up, call number "
                + std::to_string(m_greedyColouringApplyCalls) + ").";
        });
    }

    // TODO: Potential debugging needed 
    if (optNativeColour.has_value()) {
        repairColoursOutsideRange(
            graph, verticesPerLevel, startingLevel, minC, maxC, vertexColours
        );
    }
    return std::make_pair(minC, maxC);
}


std::string GraphColourer::describeVerticesPerLevel(
    ArrayOfArraysInterface<uint32_t>& verticesPerLevel,
    const ColouredGraph* graphForNewColoursPtr
) {
    const size_t levelCount = verticesPerLevel.getNumberOfNestedArrays();
    std::string description;
    for (size_t level = 0; level < levelCount; ++level) {
        auto levelVertices = verticesPerLevel.getNestedArrayView(level);
        if (levelVertices.size() == 0) continue;
        description += "Level " + std::to_string(level) + ": ";
        for (const uint32_t vIndex : levelVertices) {
            description += std::to_string(vIndex);
            if (graphForNewColoursPtr != nullptr) {
                description +=
                    " (new: " + std::to_string(graphForNewColoursPtr->getVertexColour(vIndex)) + ")";
            }
            description += " ";
        }
        description += "\n";
    }
    return description;
}


void GraphColourer::writeColoursIntoGraph(
    ColouredGraph& graph,
    ArrayOfArraysInterface<uint32_t>& verticesPerLevel,
    const std::vector<uint32_t>& vertexColours
) {
    const size_t levelCount = verticesPerLevel.getNumberOfNestedArrays();
    for (size_t level = 0; level < levelCount; ++level) {
        auto levelVertices = verticesPerLevel.getNestedArrayView(level);
        const size_t levelSize = levelVertices.size();
        for (size_t i = 0; i < levelSize; ++i) {
            const uint32_t vIndex = levelVertices[i];
            graph.setVertexColour(vIndex, vertexColours[vIndex]);
        }
    }
}


std::pair<ArrayOfArrays<uint32_t>, ArrayOfArrays<Edge>> GraphColourer::findContainersForColour(
    ColouredGraph& graph, uint32_t colour,
    ArrayOfArraysInterface<uint32_t>& verticesPerLevel,
    ArrayOfArraysInterface<Edge>& disputableEdgesPerLevel
) {
    const ColourHighlightScope highlight{graph, colour};
    return {
        graph_preprocessing::findEnabledVerticesFromErodingContainer(verticesPerLevel, graph),
        graph_preprocessing::findEnabledDisputableEdgesFromErodingContainer(
            disputableEdgesPerLevel, graph
        )
    };
}


void GraphColourer::buildColourHierarchyRecursivelyRootedAtColour(
    ColouredGraph& graph, 
    const AlgorithmParams& algorithmParams, 
    ArrayOfArraysInterface<uint32_t>& verticesPerLevel, 
    ArrayOfArraysInterface<Edge>& disputableEdgesPerLevel,
    ColourHierarchyNode& colourHierarchyRoot, 
    std::vector<uint32_t>& vertexColours, 
    uint32_t leftRecursionLevels,
    ColourAcquireFunctionT&& colourAcquireFunction
) {
    const uint32_t rootColour = colourHierarchyRoot.colour;
    logging::log_trace([this, rootColour] {
        return
            "Building colour hierarchy recursively rooted at colour " 
            + std::to_string(rootColour) + " for graph"
            + logGraphIdFragment(m_optLogGraphId)
            + "...";
    });
    logging::log_debug([this, rootColour, &verticesPerLevel] {
        return
            "Vertices for colour " 
            + std::to_string(rootColour) + " for graph"
            + logGraphIdFragment(m_optLogGraphId)
            + " at the start for recursive colour hierarchy creation at that point are as follows: \n"
            + describeVerticesPerLevel(verticesPerLevel, nullptr);
    });

    uint32_t minC = 0;
    uint32_t maxC = 0;
    {
        const ColourHighlightScope highlight{graph, rootColour};
        const auto [startingLevelValid, startingLevel] = determineTheStartingLevel(
            algorithmParams, verticesPerLevel, disputableEdgesPerLevel
        );
        logging::log_trace([this, rootColour, startingLevelValid, startingLevel] {
            return
                "Starting level for colour "
                + std::to_string(rootColour) + " for graph"
                + logGraphIdFragment(m_optLogGraphId)
                + " is startingLevel = " + std::to_string(startingLevel) + 
                (startingLevelValid ? " (valid)" : " (invalid)") + ".";
        });
        if (!startingLevelValid) return;

        std::tie(minC, maxC) = applyGreedyColouring(
            graph, algorithmParams, verticesPerLevel, 
            startingLevel, vertexColours, 
            std::forward<ColourAcquireFunctionT>(colourAcquireFunction), 
            rootColour
        );
    }

    writeColoursIntoGraph(graph, verticesPerLevel, vertexColours);
    logging::log_debug([this, rootColour, &verticesPerLevel, &graph] {
        return
            "Vertices for colour " 
            + std::to_string(rootColour) + " for graph"
            + logGraphIdFragment(m_optLogGraphId)
            + " after recolouring have been recoloured as follows: \n"
            + describeVerticesPerLevel(verticesPerLevel, &graph);
    });

    const size_t firstChildIndex = colourHierarchyRoot.childrenPtrs.size();
    for (uint32_t colour = minC; colour <= maxC; ++colour) {
        colourHierarchyRoot.addChild(colour);
    }

    if (--leftRecursionLevels == 0) return;
    for (uint32_t colour = minC; colour <= maxC; ++colour) {
        auto [verticesPerLevelInC, disputableEdgesPerLevelInC] = findContainersForColour(
            graph, colour, verticesPerLevel, disputableEdgesPerLevel
        );
        buildColourHierarchyRecursivelyRootedAtColour(
            graph, 
            algorithmParams, 
            verticesPerLevelInC, 
            disputableEdgesPerLevelInC,
            *colourHierarchyRoot.childrenPtrs[firstChildIndex + (colour - minC)], 
            vertexColours, 
            leftRecursionLevels,
            std::forward<ColourAcquireFunctionT>(colourAcquireFunction)
        );
    }
}


void GraphColourer::instantlyRerouteOfferPacketsToPreds(
    GraphInterface& graph, uint32_t minValidColour, uint32_t maxValidColour,
    uint32_t vIndex, uint32_t offeringVertexIndex, size_t k, 
    std::vector<ColouringStageMailbox>& vertexMailboxes, 
    const std::vector<uint32_t>& vertexColours, 
    std::vector<uint32_t>& Vkr
) {

    vertexMailboxes[vIndex].receivedOfferPackets.emplace_back(offeringVertexIndex);
    for (const uint32_t uIndex : graph.NR(vIndex)) {
        const uint32_t uColour = vertexColours[uIndex];
        if (uColour >= minValidColour && uColour <= maxValidColour
            && graph.getVertex(uIndex).level <= k) {

            if (uIndex == offeringVertexIndex) continue;
            if (vertexMailboxes[uIndex].lastPing != k) {
                vertexMailboxes[uIndex].resetForPing(k);
                Vkr.emplace_back(uIndex);
                instantlyRerouteOfferPacketsToPreds(
                    graph, minValidColour, maxValidColour, 
                    vIndex, uIndex, k, 
                    vertexMailboxes, vertexColours, Vkr
                );
            }
            vertexMailboxes[uIndex].receivedOfferPackets.emplace_back(offeringVertexIndex);
        }
    }
}


void GraphColourer::fillColourHierarchyNodesVector(
    ColourHierarchyNode& colourNode, 
    std::vector<ColourHierarchyNode*>& colourHierarchyNodes
) {

    colourHierarchyNodes[colourNode.colour] = &colourNode;
    for (auto& childColourNodePtr : colourNode.childrenPtrs) {
        fillColourHierarchyNodesVector(*childColourNodePtr, colourHierarchyNodes);
    }
}

}