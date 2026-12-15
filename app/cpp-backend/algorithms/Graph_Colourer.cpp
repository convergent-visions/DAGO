#include "Graph_Colourer.h"

#include "../logging/boost_logging.hpp"

namespace algorithms {

using Severity = logging::layout_service_severity_level;

/// @brief Returns the " with id = X" log fragment, or an empty string when no id is set.
static std::string logGraphIdFragment(const std::optional<std::string>& optLogGraphId) {
    return optLogGraphId.has_value() ? (" with id = " + optLogGraphId.value()) : "";
}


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
    // std::cout << "Starting level: " << startingLevel << "\n";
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
        // m_graph = &colouredGraph;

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

            // Nested function calls will disable some of these vertices, so we need to manually reenable them
            // if (i == numberOfColoursM1) continue;
            // for (size_t i=0; i<n; ++i) {
            //     auto arrayAtI = verticesPerLevel->getNestedArrayView(i);
            //     size_t m = arrayAtI.size();
            //     for (size_t j=0; j<m; ++j) {
            //         colouredGraph.enableVertex(arrayAtI[j]);
            //     }
            // }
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
    NestedArrayView<uint32_t> verticesAtKIndices = verticesPerLevel.getNestedArrayView(startingLevel);
    size_t n = verticesAtKIndices.size();
    uint32_t c = colourAcquirerFunction(n);
    const uint32_t minC = c;
    for (size_t i=0; i<n; ++i) {
        vertexColours[verticesAtKIndices[i]] = c++;
    }
    const uint32_t maxC = c-1;

    logging::log_debug(
        "Greedy colouring appliance initiated for graph"
        + logGraphIdFragment(m_optLogGraphId)
        + " at level " + std::to_string(startingLevel) 
        + " (call number " 
        + std::to_string(m_greedyColouringApplyCalls) + ")."
    );

    n = graph.getVertexCount();
    std::vector<ColouringStageMailbox> vertexMailboxes(n, ColouringStageMailbox{}); 
    std::vector<uint32_t> Vkr;
    std::vector<uint32_t> Vnu;
    std::vector<uint32_t> Vmu;
    std::unordered_set<uint32_t> C;
    std::unordered_map<uint32_t, uint64_t> vertexOfferSummaryMap;
    std::string vertexOfferSummaryMapStr;
    // TODO: come up with a better way of merge set management than shared pointers.
    // Could implement Union/Find.
    std::vector<std::shared_ptr<std::unordered_set<uint32_t>>> mergeSetsPointers(n, nullptr);

    const bool traceVvEnabled = logging::isLoggingEnabled(Severity::trace_vv);
    const bool traceEnabled = logging::isLoggingEnabled(Severity::trace);

    n = verticesPerLevel.getNumberOfNestedArrays();
    for (size_t k=startingLevel; k<n; ++k) {
        verticesAtKIndices = verticesPerLevel.getNestedArrayView(k); // could be optimized
        Vkr.clear();
        Vnu.clear();
        size_t nk = verticesAtKIndices.size();
        for (size_t i=0; i<nk; ++i) {
            uint32_t uIndex = verticesAtKIndices[i];
            Vkr.emplace_back(uIndex);
            vertexMailboxes[uIndex].resetForPing(k);
        }

        for (size_t i=0; i<nk; ++i) {
            uint32_t uIndex = verticesAtKIndices[i];
            for (const uint32_t vIndex : graph.N(uIndex)) {
                if (optNativeColour.has_value() &&
                    optNativeColour.value() != static_cast<ColouredGraph&>(graph).getVertexColour(vIndex)) {
                    
                    continue;
                }
                if (vertexMailboxes[vIndex].lastPing != k) {
                    Vnu.emplace_back(vIndex);
                    vertexMailboxes[vIndex].resetForPing(k);
                }
                instantlyRerouteOfferPacketsToPreds(
                    graph, minC, maxC, vIndex, uIndex, k, 
                    vertexMailboxes, vertexColours, Vkr
                );
            }
        }

        for (const uint32_t vIndex : Vnu) {
            vertexOfferSummaryMap.clear();
            vertexOfferSummaryMapStr.clear();
            for (const uint32_t uIndex : vertexMailboxes[vIndex].receivedOfferPackets) {
                // uint64_t{} == 0, so an explicit zero initialisation is not needed
                const uint32_t offeredColour = vertexColours[uIndex];
                ++vertexOfferSummaryMap[offeredColour];
                if (!traceVvEnabled) continue;
            
                if (!vertexOfferSummaryMapStr.empty()) {
                    vertexOfferSummaryMapStr += ", "; 
                }
                vertexOfferSummaryMapStr += "(" + std::to_string(uIndex) + ", c=" + std::to_string(offeredColour) + " )";
            }

            logging::log_trace_vv([&] {
                return
                    "Vertex offer summary map for v = " + std::to_string(vIndex) +
                    ": " + vertexOfferSummaryMapStr + ".";
            });

            uint32_t chosenColour = 0;
            uint64_t bestOfferCount = 0;
            for (const auto& [c, cCount] : vertexOfferSummaryMap) {
                if (cCount > bestOfferCount) {
                    chosenColour = c;
                    bestOfferCount = cCount;
                }
            }

            logging::log_trace_v([&] {
                return
                    "Chosen colour for v = " + std::to_string(vIndex) +
                    ": " + std::to_string(chosenColour) + ".";
            });

            vertexColours[vIndex] = chosenColour;
        }
        logging::log_trace([&] {
            return
                "Graph"
                + logGraphIdFragment(m_optLogGraphId)
                + " has just had its colours computed for k = " + std::to_string(k)
                + " (intial greedy assignment, call number "
                + std::to_string(m_greedyColouringApplyCalls) + ").";
        });

        for (const uint32_t uIndex : Vkr) {
            mergeSetsPointers[uIndex] = std::make_shared<std::unordered_set<uint32_t>>(
                std::initializer_list<uint32_t>{uIndex}
            );
        }
        
        for (const uint32_t uIndex : Vkr) {
            vertexOfferSummaryMap.clear();
            for (const uint32_t vIndex : vertexMailboxes[uIndex].receivedOfferPackets) {
                ++vertexOfferSummaryMap[vIndex];
            }

            for (const auto& [vIndex, vCount] : vertexOfferSummaryMap) {
                if (!algorithmParams.shouldMergeFunction(k, vCount)) continue;
                auto& setUPtr = mergeSetsPointers[uIndex];
                auto& setVPtr = mergeSetsPointers[vIndex];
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

        for (const uint32_t uIndex : Vkr) {
            auto& setU = *mergeSetsPointers[uIndex];
            if (setU.size() <= 1) continue; 
            C.clear();
            for (const uint32_t vIndex : setU) {
                C.emplace(vertexColours[vIndex]);
            }

            if (C.size() == 1) continue;
            Vmu.clear();
            std::string setUStr;
            std::string VmuStr;
            if (traceEnabled) {
                setUStr = "{";
                VmuStr = "{";
            }

            for (const uint32_t xIndex : setU) {
                for (const uint32_t vIndex : graph.N(xIndex)) {
                    auto& mailboxV = vertexMailboxes[vIndex];
                    if (mailboxV.lastPing != k || graph.getVertex(vIndex).level <= k) continue;
                    if (mailboxV.lastPing != -1) {
                        mailboxV.lastPing = -1; 
                        Vmu.emplace_back(vIndex);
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
                    auto& mailboxV = vertexMailboxes[vIndex];
                    if (mailboxV.lastPing != -1 || graph.getVertex(vIndex).level <= k) continue;
                    mailboxV.lastPing = k; 
                }
            }

            uint32_t bestColour = 0;
            uint64_t baseScore = calculateSimpleScoreForColouring<std::vector<uint32_t>>(graph, &Vmu, vertexColours);
            baseScore += calculateSimpleScoreForColouring<std::unordered_set<uint32_t>>(graph, &setU, vertexColours);
            uint64_t bestScore = baseScore;

            std::vector<std::pair<uint32_t, uint32_t>> baseColouring;
            baseColouring.reserve(setU.size() + Vmu.size());
            std::string baseColouringStr;
            if (traceEnabled) baseColouringStr = "[";

            for (const uint32_t xIndex : setU) {
                baseColouring.emplace_back(xIndex, vertexColours[xIndex]);
                if (!traceEnabled) continue;
                baseColouringStr += "{" + std::to_string(xIndex) + ": " + std::to_string(vertexColours[xIndex]) + "} ";
            }
            for (const uint32_t vIndex : Vmu) {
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

            for (const uint32_t c : C) {
                for (const uint32_t xIndex : setU) vertexColours[xIndex] = c;
                applyBestColouring<std::vector<uint32_t>>(graph, c, Vmu, vertexColours);
                uint64_t score = 0;
                score += calculateSimpleScoreForColouring<std::vector<uint32_t>>(graph, &Vmu, vertexColours);
                score += calculateSimpleScoreForColouring<std::unordered_set<uint32_t>>(graph, &setU, vertexColours);
                if (score < bestScore) {
                    bestScore = score;
                    bestColour = c;
                }
                // rollback colours
                for (const auto [xIndex, xColour] : baseColouring) {
                    vertexColours[xIndex] = xColour;
                }
            }

            if (bestColour != 0) {
                for (const uint32_t xIndex : setU) vertexColours[xIndex] = bestColour;
                applyBestColouring<std::vector<uint32_t>>(graph, bestColour, Vmu, vertexColours);
            }
        }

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
    if (!optNativeColour.has_value()) return std::make_pair(minC, maxC);

    for (uint32_t k=startingLevel; k<n; ++k) {
        verticesAtKIndices = verticesPerLevel.getNestedArrayView(k);
        uint32_t nk = verticesAtKIndices.size();
        for (uint32_t i=0; i<nk; ++i) {
            uint32_t uIndex = verticesAtKIndices[i];
            uint32_t uColour = vertexColours[uIndex];
            if (uColour >= minC && uColour <= maxC) continue;
            auto Nu = graph.N(uIndex);
            auto Nru = graph.N(uIndex);

            std::unordered_map<uint32_t, uint32_t> uColourAdjacentColourMap;
            for (uint32_t vIndex : Nu) {
                uint32_t vColour = vertexColours[vIndex];
                if (vColour < minC && vColour > maxC) continue;
                ++uColourAdjacentColourMap[vColour];
            }

            for (uint32_t wIndex : Nru) {
                uint32_t wColour = vertexColours[wIndex];
                if (wColour < minC && wColour > maxC) continue;
                ++uColourAdjacentColourMap[wColour];
            }

            int64_t bestColour{-1}, bestColourScore{-1};
            for (const auto& [c, cScore] : uColourAdjacentColourMap) {
                if (cScore > static_cast<int64_t>(bestColourScore)) {
                    bestColour = c;
                    bestColourScore = cScore;
                }
            }

            vertexColours[uIndex] = bestColour;
            if (bestColour == -1) {
                // TODO: Change it to become `minC` / `maxC` depending on interspring
                // TODO: On second thoughts it probably doesn't matter.
                vertexColours[uIndex] = minC;
            }
        }
    }

    return std::make_pair(minC, maxC);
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
    // uint32_t colourOffset
) {

    uint32_t rootColour = colourHierarchyRoot.colour;
    logging::log_trace(
        "Building colour hierarchy recursively rooted at colour " 
        + std::to_string(rootColour) + " for graph"
        + logGraphIdFragment(m_optLogGraphId)
        + "..." 
    );

    uint32_t n = verticesPerLevel.getNumberOfNestedArrays();
    if (logging::isLoggingEnabled(Severity::debug)) {
        std::string verticesPerLevelStr;
        for (uint32_t i=0; i<n; ++i) {
            auto viewCI = verticesPerLevel.getNestedArrayView(i);
            if (viewCI.size() == 0) continue;
            verticesPerLevelStr += "Level " + std::to_string(i) + ": ";
            for (uint32_t vIndex : viewCI) {
                verticesPerLevelStr += std::to_string(vIndex) + " ";
            }
            verticesPerLevelStr += "\n";
        }
        logging::log_debug(
            "Vertices for colour " 
            + std::to_string(rootColour) + " for graph"
            + logGraphIdFragment(m_optLogGraphId)
            + " at the start for recursive colour hierarchy creation at that point are as follows: \n" +
            verticesPerLevelStr 
        );
    }

    graph.highlightColour(rootColour);
    auto [startingLevelValid, startingLevel] = determineTheStartingLevel(
        algorithmParams, verticesPerLevel, disputableEdgesPerLevel
    );
    logging::log_trace(
        "Starting level for colour "
        + std::to_string(rootColour) + " for graph"
        + logGraphIdFragment(m_optLogGraphId)
        + " is startingLevel = " + std::to_string(startingLevel) + 
        (startingLevelValid ? " (valid)" : " (invalid)") + "." 
    );
    if (!startingLevelValid) {
        graph.disableColourHighlighting();
        return;
    }
    uint32_t minC, maxC;
    
    // Enable only that part of the graph is of `rootColour`
    // static_cast<ColouredGraph&>(graph).disableAllVertices();
    // size_t n, m;
    // n = verticesPerLevel.getNumberOfNestedArrays();
    // for (size_t i=0; i<n; ++i) {
    //     auto arrayAtI = verticesPerLevel.getNestedArrayView(i);
    //     m = arrayAtI.size();
    //     for (size_t j=0; j<m; ++j) {
    //         static_cast<ColouredGraph&>(graph).enableVertex(arrayAtI[j]);
    //     }
    // }

    std::tie(minC, maxC) = applyGreedyColouring(
        graph, algorithmParams, verticesPerLevel, 
        startingLevel, vertexColours, 
        std::forward<ColourAcquireFunctionT>(colourAcquireFunction), 
        rootColour
    );
    graph.disableColourHighlighting();

    n = verticesPerLevel.getNumberOfNestedArrays();
    for (size_t i=0; i<n; ++i) {
        auto arrayAtI = verticesPerLevel.getNestedArrayView(i);
        uint32_t m = arrayAtI.size();
        for (size_t j=0; j<m; ++j) {
            uint32_t vIndex = arrayAtI[j];
            graph.setVertexColour(vIndex, vertexColours[vIndex]);
        }
    }

    n = verticesPerLevel.getNumberOfNestedArrays();
    if (logging::isLoggingEnabled(Severity::debug)) {
        std::string verticesPerLevelAfterRecolouring;
        for (uint32_t i=0; i<n; ++i) {
            auto viewCI = verticesPerLevel.getNestedArrayView(i);
            if (viewCI.size() == 0) continue;
            verticesPerLevelAfterRecolouring += "Level " + std::to_string(i) + ": ";
            for (uint32_t vIndex : viewCI) {
                verticesPerLevelAfterRecolouring += std::to_string(vIndex) + " (new: " + std::to_string(graph.getVertexColour(vIndex)) + ") " ;
            }
            verticesPerLevelAfterRecolouring += "\n";
        }
        logging::log_debug(
            "Vertices for colour " 
            + std::to_string(rootColour) + " for graph"
            + logGraphIdFragment(m_optLogGraphId)
            + " after recolouring have been recoloured as follows: \n" +
            verticesPerLevelAfterRecolouring 
        );
    }

    size_t numberOfNewColoursM1 = maxC - minC;
    uint32_t c = minC;
    for (uint32_t i=0; i<=numberOfNewColoursM1; ++i) {
        colourHierarchyRoot.addChild(c++);
    }
    if (c-1 != maxC) {
        throw std::runtime_error{
            "Graph Colourer error: min colour is not equal to max colour after incrementing in the loop"
        };
    }

    // std::unique_ptr<ArrayOfArraysInterface<uint32_t>> verticesPerLevel = std::move(m_verticesPerLevel);
    // std::unique_ptr<ArrayOfArraysInterface<Edge>> disputableEdgesPerLevel = std::move(m_disputableEdgesPerLevel);
    // const auto& graph = *m_graph;

    if (--leftRecursionLevels == 0) return;
    c = minC;
    for (uint32_t i=0; i<=numberOfNewColoursM1; ++i) {
        graph.highlightColour(c);
        ArrayOfArrays<uint32_t> verticesPerLevelInC =
            graph_preprocessing::findEnabledVerticesFromErodingContainer(
                verticesPerLevel, graph
            );
        ArrayOfArrays<Edge> disputableEdgesPerLevelInC =
            graph_preprocessing::findEnabledDisputableEdgesFromErodingContainer(
                disputableEdgesPerLevel, graph
            );
        graph.disableColourHighlighting();
        buildColourHierarchyRecursivelyRootedAtColour(
            graph, 
            algorithmParams, 
            verticesPerLevelInC, 
            disputableEdgesPerLevelInC,
            *colourHierarchyRoot.childrenPtrs[i], 
            vertexColours, 
            leftRecursionLevels,
            std::forward<ColourAcquireFunctionT>(colourAcquireFunction)
        );
        ++c;

        // Nested function calls will disable some of these vertices, so we need to manually reenable them
        // if (i == numberOfNewColoursM1) continue;
        // for (size_t i=0; i<n; ++i) {
        //     auto arrayAtI = verticesPerLevel.getNestedArrayView(i);
        //     uint32_t m = arrayAtI.size();
        //     for (size_t j=0; j<m; ++j) {
        //         static_cast<ColouredGraph&>(graph).enableVertex(arrayAtI[j]);
        //     }
        // }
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

    // std::cout << colourNode.colour << "\n";
    colourHierarchyNodes[colourNode.colour] = &colourNode;
    for (auto& childColourNodePtr : colourNode.childrenPtrs) {
        fillColourHierarchyNodesVector(*childColourNodePtr, colourHierarchyNodes);
    }
}

}