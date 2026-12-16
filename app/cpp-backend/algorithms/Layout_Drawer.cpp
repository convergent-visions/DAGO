#include "Layout_Drawer.h"

#include <limits>
#include <execution>
#include <random>

#include "../utils/input_generation_for_qap.h"
#include "../graph-preprocessing/assign_levels.h"

namespace algorithms {

namespace {

constexpr double EPS_FOR_SIGNUM = 1e-6;
constexpr size_t MIN_ARR_SIZE_TO_SORT_WITH_MULTITHREADING = 80;

/// @brief Adds the X and Y contributions to the accumulated force.
void accumulateInterspring(CartesianCoords& total, const CartesianCoords& contribution) {
    total.first += contribution.first;
    total.second += contribution.second;
}

/// @brief Returns the sign of a value, reading anything below the epsilon as zero.
int signum(double value) {
    if (std::abs(value) < EPS_FOR_SIGNUM) return 0;
    return value < 0 ? -1 : 1;
}

/// @brief Returns the vertex a colour hierarchy node is rooted at.
uint32_t colourRootOf(const ColourHierarchyNode& colourNode) {
    return colourNode.verticesOfColour.front();
}

/// @brief Orders a level's vertices by a per vertex score, smallest score first.
template <typename LevelVerticesT, typename ScoreFn>
std::vector<std::pair<uint32_t, double>> orderLevelByScore(
    LevelVerticesT& levelVertices, ScoreFn score
) {
    const size_t levelSize = levelVertices.size();
    std::vector<std::pair<uint32_t, double>> orderedLevel;
    orderedLevel.reserve(levelSize);
    for (size_t i = 0; i < levelSize; ++i) {
        const uint32_t vIndex = levelVertices[i];
        orderedLevel.emplace_back(vIndex, score(vIndex));
    }
    std::sort(
        orderedLevel.begin(), orderedLevel.end(), 
        [](const auto& a, const auto& b) -> bool {
            return a.second < b.second;
        }
    );
    return orderedLevel;
}

/// @brief Returns the index of the first group holding at least one vertex.
/// @return The group count when every group is empty.
size_t findFirstNonEmptyLevel(ArrayOfArraysInterface<uint32_t>& levels) {
    const size_t levelCount = levels.getNumberOfNestedArrays();
    size_t level = 0;
    while (level < levelCount && levels.getNestedArrayView(level).size() == 0) {
        ++level;
    }
    return level;
}

}

auto& findMaxColourIndexInColourHierarchy = utils::findMaxColourIndexInColourHierarchy;
auto& assignLevelsInGraph = graph_preprocessing::assignLevelsInGraph;

void LayoutDrawer::constructPinkAndBlueIndices() {
    logging::log_trace([this] {
        return
            "Performing pink and blue indices construction for graph"
            + (m_optLogGraphId.has_value() ? (" with id = " + m_optLogGraphId.value()) : "")
            + "...";
    });

    constexpr logging::layout_service_severity_level pinkAndBlueIndicesStrLoggingLevel =
        logging::layout_service_severity_level::debug;
    const bool wantIndicesString =
        logging::getConsoleLoggingLevel() <= pinkAndBlueIndicesStrLoggingLevel
        || logging::getFileLoggingLevel() <= pinkAndBlueIndicesStrLoggingLevel;

    std::string pinkIndicesString{}, blueIndicesString{};
    uint32_t pinkIndex{0}, blueIndex{0};
    if (wantIndicesString) {
        performPinkIndicesConstruction(pinkIndex, std::ref(pinkIndicesString));
        performBlueIndicesConstruction(blueIndex, std::ref(blueIndicesString));
    } else {
        performPinkIndicesConstruction(pinkIndex);
        performBlueIndicesConstruction(blueIndex);
    }

    logging::log_debug([&] {
        return
            "Successfully performed pink and blue indices construction for graph"
            + (m_optLogGraphId.has_value() ? (" with id = " + m_optLogGraphId.value()) : "")
            + ", pinkIndices = " + pinkIndicesString
            + ", blueIndices = " + blueIndicesString + ".";
    });
}


void LayoutDrawer::prepareColourNodesArray() {
    const auto& graph = *m_graph;
    emplaceColourNodesInArray();
    const uint32_t colourNodeCount = m_colourNodesPtrs.size();
    for (uint32_t c = 0; c < colourNodeCount; ++c) {
        std::sort(
            m_colourNodesPtrs[c]->verticesOfColour.begin(), 
            m_colourNodesPtrs[c]->verticesOfColour.end(), 
            [&graph](const uint32_t& a, const uint32_t& b) -> bool {
                return (graph.getVertex(a).level < graph.getVertex(b).level);
            }
        );
    }
    buildfirstVertexOfColourForLevelMarkers();

    logging::log_debug([this, colourNodeCount] {
        std::string colourNodesArrayStr = "[";
        for (uint32_t i = 0; i < colourNodeCount; ++i) {
            colourNodesArrayStr += (colourNodesArrayStr.size() > 1 ? ", " : "");
            colourNodesArrayStr += "<index=" + std::to_string(i) + ", ";
            if (m_colourNodesPtrs[i] == nullptr) colourNodesArrayStr += "null";
            else colourNodesArrayStr += std::to_string(m_colourNodesPtrs[i]->colour);
            colourNodesArrayStr += ">";
        }
        colourNodesArrayStr += "]";
        return
            "Finished emplacing colour nodes in array, this being the final result: " +
            colourNodesArrayStr + ".";
    });
}


void LayoutDrawer::buildCumulativeInterspringForces(
    const ArrayOfArraysInterface<uint32_t>& verticesPerLevel
) {
    logging::log_trace([this] {
        return
            "Performing cumulative interspring force array construction for graph"
            + (m_optLogGraphId.has_value() ? (" with id = " + m_optLogGraphId.value()) : "")
            + "...";
    });

    auto equalColourDepthColourFinder = [this](uint32_t uColour, uint32_t vColour) -> std::pair<uint32_t, uint32_t> {
        uint32_t uDepth = (this->m_colourNodesPtrs)[uColour]->depth;
        uint32_t vDepth = (this->m_colourNodesPtrs)[vColour]->depth;
        if (uDepth == vDepth) return {uColour, vColour};
        else if (uDepth > vDepth) {
            ColourHierarchyNode* nu = (this->m_colourNodesPtrs)[uColour];
            while (nu->depth != vDepth) {
                nu = const_cast<ColourHierarchyNode*>(nu->parent);
            }

            return {nu->colour, vColour};
        } else {
            ColourHierarchyNode* nv = (this->m_colourNodesPtrs)[vColour];
            while (nv->depth != uDepth) {
                nv = const_cast<ColourHierarchyNode*>(nv->parent);
            }

            return {uColour, nv->colour};
        }
    };

    buildBaseCumFInterspring(
        std::forward<EqualColourDepthColourFinderT>(equalColourDepthColourFinder)
    );
    transferFInterspringUpwards(verticesPerLevel);

    logging::log_debug([this] {
        return
            "Performed cumulative interspring force array construction for graph"
            + (m_optLogGraphId.has_value() ? (" with id = " + m_optLogGraphId.value()) : "")
            + ".";
    });
}


void LayoutDrawer::initialiseLayoutPositions(size_t vertexCount) {
    m_layoutPositions = std::vector<std::pair<double, double>>(vertexCount, {0, 0});
    m_layoutXPositionsWrapperPtr.reset(
        new OnePairFieldArrayWrapper<double, double, double, 1>(m_layoutPositions)
    );
    m_lastFpIndices = std::vector<std::pair<int64_t, std::vector<uint32_t>>>(vertexCount, {-1, {}});
}


double LayoutDrawer::drawFirstLevelColourSubgraphs(ColourHierarchyNode& rootColourNode) {
    auto& graph = *m_graph;
    double offsetFromZero = 0;
    double previousRightXBorder = 0;
    double rightBoxBoundForUncoloured = 0;

    for (const auto& firstLevelColourNodePtr : rootColourNode.childrenPtrs) {
        if (firstLevelColourNodePtr->verticesOfColour.empty()) continue;
        ArrayOfArrays<uint32_t> verticesPerLevelForColour = graph_preprocessing::findVerticesPerLevels(
            firstLevelColourNodePtr->verticesOfColour, graph
        );

        const double WColour =
            0.5 * m_epsilonsForVertices.dataAtOrDefault(colourRootOf(*firstLevelColourNodePtr));
        offsetFromZero += std::max(
            previousRightXBorder - (offsetFromZero - WColour) + m_algorithmParams.firstLevelChildPadding,
            0.0
        );
        const double fixedChildRightBoxBound = findLayoutForColouredSubgraph(
            verticesPerLevelForColour, {offsetFromZero, 0}, 
            {offsetFromZero - WColour, offsetFromZero + WColour}
        );
        previousRightXBorder = fixedChildRightBoxBound + m_algorithmParams.firstLevelChildPadding;
        offsetFromZero += (2.0 * WColour) + m_algorithmParams.firstLevelChildPadding;
        rightBoxBoundForUncoloured = offsetFromZero;
    }

    return rightBoxBoundForUncoloured;
}


double LayoutDrawer::findRightBoxBoundForUncoloured(
    ArrayOfArraysInterface<uint32_t>& verticesPerLevel,
    double leftBound, double rightBoundFromColours
) const {
    const size_t levelCount = verticesPerLevel.getNumberOfNestedArrays();
    uint32_t maxWidthOfUncoloured = 0;
    for (size_t level = 0; level < levelCount; ++level) {
        maxWidthOfUncoloured = std::max(
            maxWidthOfUncoloured, 
            static_cast<uint32_t>(verticesPerLevel.getNestedArrayView(level).size())
        );
    }

    return std::max(
        std::max(
            m_algorithmParams.minBoxWidthForUncoloured, 
            rightBoundFromColours - leftBound
        ), 
        leftBound + m_algorithmParams.epsilonForColourRootCalculator(maxWidthOfUncoloured)
    );
}


size_t LayoutDrawer::findLastLevelWithNoColoured(
    ArrayOfArraysInterface<uint32_t>& verticesPerLevel
) const {
    const auto& graph = *m_graph;
    const size_t levelCount = verticesPerLevel.getNumberOfNestedArrays();
    size_t lastLevelWithNoColoured = 0;
    for (size_t level = 0; level < levelCount; ++level) {
        auto levelView = verticesPerLevel.getNestedArrayView(level);
        bool levelHoldsAColour = false;
        for (uint32_t vIndex : levelView) {
            if (graph.getVertexColour(vIndex) != 0) {
                levelHoldsAColour = true;
                break;
            }
        }
        if (levelHoldsAColour) break;
        lastLevelWithNoColoured = level;
    }
    return lastLevelWithNoColoured;
}


std::vector<CartesianCoords> LayoutDrawer::findLayoutForGraph(
    ColouredGraph& graph, ColourHierarchyNode& rootColourNode, double defaultEpsilon
) {
    logging::log_trace([this] {
        return
            "Computing layout for graph"
            + (m_optLogGraphId.has_value() ? (" with id = " + m_optLogGraphId.value()) : "")
            + "...";
    });
    m_graph = &graph;
    m_rootColourNode = &rootColourNode;

    const size_t vertexCount = graph.getVertexCount();
    const uint32_t maxColourIndex = findMaxColourIndexInColourHierarchy(rootColourNode);
    m_pinkIndices = std::vector<uint32_t>(maxColourIndex+1);
    m_blueIndices = std::vector<uint32_t>(maxColourIndex+1);
    m_maxColour = maxColourIndex;

    constructPinkAndBlueIndices();

    ArrayOfArrays<uint32_t> verticesPerLevel = graph_preprocessing::findVerticesPerLevels(graph);
    const size_t levelCount = verticesPerLevel.getNumberOfNestedArrays();
    m_maxYCoordForALevel = std::vector<double>(levelCount, 0.0);
    m_cumYCoordDiffForLevels = std::vector<long double>(levelCount, 0.0);
    m_termCountForLevels = std::vector<uint32_t>(levelCount, 0);

    prepareColourNodesArray();
    buildCumulativeInterspringForces(verticesPerLevel);

    m_epsilonsForVertices = SparseArray<double>(vertexCount, defaultEpsilon);
    findEpsilonsForColourRoots();
    initialiseLayoutPositions(graph.getVertexCount());

    const double leftBoxBoundForUncoloured = 0;
    const double rightBoundFromColours = drawFirstLevelColourSubgraphs(rootColourNode);
    fixUpwardPointingEdgesInColourNodeChildren(rootColourNode);

    if (!rootColourNode.childrenPtrs.empty()) {
        const auto colourOrder = findNestedColourOrder();
        if (!colourOrder.empty()) {
            drawNestedColourSubgraphs(colourOrder);
        }
    }

    const double rightBoxBoundForUncoloured = findRightBoxBoundForUncoloured(
        verticesPerLevel, leftBoxBoundForUncoloured, rightBoundFromColours
    );
    const size_t lastLevelWithNoColoured = findLastLevelWithNoColoured(verticesPerLevel);

    logging::log_trace([this] {
        return
            "Computing layout for uncoloured part of the graph"
            + (m_optLogGraphId.has_value() ? (" with id = " + m_optLogGraphId.value()) : "")
            + "...";
    });
    if (lastLevelWithNoColoured == levelCount-1) {
        findLayoutForColouredSubgraph(
            verticesPerLevel, {0, 0}, {leftBoxBoundForUncoloured, rightBoxBoundForUncoloured}
        );
        // Adjust Y coordinates to ensure uniform levels, might be changed if we find something better
        adjustYCoordinatesToUniformLevels();
        return m_layoutPositions;
    }

    drawUncolouredPartOfGraph(
        verticesPerLevel, lastLevelWithNoColoured, 
        {leftBoxBoundForUncoloured, rightBoxBoundForUncoloured}
    );
    logging::log_info([this] {
        return
            "Concluded computing layout for uncoloured part of the graph"
            + (m_optLogGraphId.has_value() ? (" with id = " + m_optLogGraphId.value()) : "")
            + "...";
    });

    const bool nestedColoursExist = (m_maxColour - (rootColourNode.childrenPtrs.size()));
    if (nestedColoursExist) adjustAllYCoordinatesToSatisifyDownwardFlow();

    // Adjust Y coordinates to ensure uniform levels, might be changed if we find something better
    adjustYCoordinatesToUniformLevels();
    return m_layoutPositions;
}


void LayoutDrawer::performPinkIndicesConstruction(
    uint32_t& currentPink,
    std::optional<std::reference_wrapper<std::string>> optPinkIndicesStrRef, 
    std::optional<std::reference_wrapper<ColourHierarchyNode>> optColourNode
) {

    auto& colourNode = optColourNode.has_value()
        ? optColourNode.value().get()
        : *m_rootColourNode;

    uint32_t colour = colourNode.colour;
    if (optPinkIndicesStrRef.has_value()) {
        optPinkIndicesStrRef.value().get() += std::to_string(colour) + "->" + std::to_string(currentPink) + " ";
    }
    m_pinkIndices[colour] = currentPink++;
    size_t n = colourNode.childrenPtrs.size();
    for (size_t i=0; i<n; ++i) {
        auto& colourNodeChild = *colourNode.childrenPtrs[i];
        performPinkIndicesConstruction(
            currentPink, optPinkIndicesStrRef, 
            std::ref(colourNodeChild)
        );
    }
}


void LayoutDrawer::performBlueIndicesConstruction(
    uint32_t& currentBlue, 
    std::optional<std::reference_wrapper<std::string>> optBlueIndicesStrRef, 
    std::optional<std::reference_wrapper<ColourHierarchyNode>> optColourNode
) {

    auto& colourNode = optColourNode.has_value()
        ? optColourNode.value().get()
        : *m_rootColourNode;

    uint32_t colour = colourNode.colour;
    if (optBlueIndicesStrRef.has_value()) {
        optBlueIndicesStrRef.value().get() += std::to_string(colour) + "->" + std::to_string(currentBlue) + " ";
    }
    m_blueIndices[colour] = currentBlue++;
    int64_t n = colourNode.childrenPtrs.size();
    for (int64_t i=n-1; i>=0; --i) {
        auto& colourNodeChild = *colourNode.childrenPtrs[i];
        performBlueIndicesConstruction(
            currentBlue, optBlueIndicesStrRef, 
            std::ref(colourNodeChild)
        );
    }
}


void LayoutDrawer::performEmplacingColourNodesInArrayForColourSubtree(
    std::optional<std::reference_wrapper<ColourHierarchyNode>> optColourNode
) {

    auto& colourNode = optColourNode.has_value()
        ? optColourNode.value().get()
        : *m_rootColourNode;

    m_colourNodesPtrs[colourNode.colour] = &colourNode;    
    for (auto& colourNodeChildPtr : colourNode.childrenPtrs) {
        performEmplacingColourNodesInArrayForColourSubtree(std::ref(*colourNodeChildPtr));
    }
}


void LayoutDrawer::emplaceColourNodesInArray() {
    auto maxColourP1 = m_maxColour+1;
    m_colourNodesPtrs = std::vector<ColourHierarchyNode*>(maxColourP1, nullptr);
    m_colourSubgraphAlreadyDrawn = std::vector<bool>(maxColourP1, false);
    m_colourSubgraphsXBoxBounds.resize(maxColourP1);
    m_colourSubgraphsLargestYCoords.resize(maxColourP1);
    performEmplacingColourNodesInArrayForColourSubtree();
}


void LayoutDrawer::buildfirstVertexOfColourForLevelMarkers() {
    auto& graph = *m_graph;
    uint32_t n = graph.getVertexCount();
    uint32_t maxLevelInGraph = 0;
    for (uint32_t i=0; i<n; ++i) {
        maxLevelInGraph = std::max(
            maxLevelInGraph, 
            static_cast<uint32_t>(graph.getVertex(i).level)
        );
    }

    m_firstVertexOfColourForLevelMarkers = SparseMatrix<uint32_t, false>(m_maxColour+1, maxLevelInGraph+1);
    for (uint32_t c=0; c<=m_maxColour; ++c) {
        const ColourHierarchyNode& colourNodeC = *(m_colourNodesPtrs[c]);
        const std::vector<uint32_t>& verticesOfColourC = colourNodeC.verticesOfColour;

        int64_t m = verticesOfColourC.size();
        if (m == 0) continue;
        uint32_t previousLevel = graph.getVertex(verticesOfColourC[0]).level;
        m_firstVertexOfColourForLevelMarkers.at(c, previousLevel) = 0;

        for (int64_t i=1; i<m; ++i) {
            uint32_t currentLevel = graph.getVertex(verticesOfColourC[i]).level;
            if (currentLevel != previousLevel) {
                m_firstVertexOfColourForLevelMarkers.at(c, currentLevel) = i;
            }

            previousLevel = currentLevel;
        }
    }
}


void LayoutDrawer::buildBaseCumFInterspring(EqualColourDepthColourFinderT&& equalColourDepthColourFinder) {
    auto& graph = *m_graph;
    size_t n = graph.getVertexCount();
    m_cumFInterspring = SparseArray<std::pair<double, double>>(n, {0, 0});

    for (uint32_t uIndex=0; uIndex<n; ++uIndex) {
        if (data_structures::shouldSkipVertex(graph, uIndex)) continue;
        uint32_t uLevel = graph.getVertex(uIndex).level;
        uint32_t uColour = graph.getVertexColour(uIndex);
        if (uColour == 0) continue;

        uint32_t uPinkIndex = m_pinkIndices[uColour];
        uint32_t uBlueIndex = m_blueIndices[uColour];

        const auto Nu = graph.N(uIndex);
        for (uint32_t vIndex : Nu) {
            uint32_t vColour = graph.getVertexColour(vIndex);
            if (vColour == 0) continue;
            // else if (!(m_pinkIndices[vColour] > uPinkIndex || m_blueIndices[vColour] > uBlueIndex)) continue;
            uint32_t vPinkIndex = m_pinkIndices[vColour];
            uint32_t vBlueIndex = m_blueIndices[vColour];
            if (!((
                vPinkIndex > uPinkIndex && vBlueIndex < uBlueIndex        
            ) || (vPinkIndex < uPinkIndex && vBlueIndex > uBlueIndex))) {
                continue;
            }

            uint32_t uColourFixed, vColourFixed;
            std::tie(uColourFixed, vColourFixed) = equalColourDepthColourFinder(uColour, vColour);

            const auto contribution = m_algorithmParams.FInterspringCalculator(
                uColourFixed, uLevel, vColourFixed, graph.getVertex(vIndex).level
            );
            logging::log_trace_v([&] {
                return
                    "For u = " + std::to_string(uIndex) + ", v = " + std::to_string(vIndex) + " adding (" +
                    std::to_string(contribution.first) + ", " +
                    std::to_string(contribution.second) + ") to u cum interspring.";
            });
            accumulateInterspring(m_cumFInterspring[uIndex], contribution);
        }

        const auto Nru = graph.NR(uIndex);
        for (uint32_t wIndex : Nru) {
            uint32_t wColour = graph.getVertexColour(wIndex);
            if (!(m_pinkIndices[wColour] > uPinkIndex || m_blueIndices[wColour] > uBlueIndex)) continue;
            
            uint32_t uColourFixed, wColourFixed;
            std::tie(uColourFixed, wColourFixed) = equalColourDepthColourFinder(uColour, wColour);

            const auto contribution = m_algorithmParams.FInterspringCalculator(
                uColourFixed, uLevel, wColourFixed, graph.getVertex(wIndex).level
            );
            accumulateInterspring(m_cumFInterspring[uIndex], contribution);
        }
    }
}


void LayoutDrawer::transferFInterspringUpwards(const ArrayOfArraysInterface<uint32_t>& verticesPerLevel) {
    auto& graph = *m_graph;
    int64_t n = verticesPerLevel.getNumberOfNestedArrays();
    for (int64_t k=n-1; k>=0; --k) {
        auto Vk = const_cast<ArrayOfArraysInterface<uint32_t>&>(verticesPerLevel).getNestedArrayView(k);
        size_t nk = Vk.size();

        for (size_t i=0; i<nk; ++i) {
            uint32_t uIndex = Vk[i];
            uint32_t uColour = graph.getVertexColour(uIndex);
            auto cumFInterspringU = m_cumFInterspring.dataAtOr(uIndex, {0, 0});

            for (uint32_t wIndex : graph.NR(uIndex)) {
                if (uColour != graph.getVertexColour(wIndex)) continue;
                const auto contribution = m_algorithmParams.FInterspringPushUpwardsValueCalculator(
                    cumFInterspringU
                );
                accumulateInterspring(m_cumFInterspring[wIndex], contribution);
            }
        }
    }
}


uint32_t LayoutDrawer::findMaxWidthForColourSubgraphNotNested(uint32_t colourRootIndex) {
    auto& graph = *m_graph;
    uint32_t colour = graph.getVertexColour(colourRootIndex);
    auto& colourNode = *m_colourNodesPtrs[colour];
    uint32_t numberOfLevels = 0;
    for (uint32_t vIndex : colourNode.verticesOfColour) {
        if (data_structures::shouldSkipVertex(graph, vIndex)) continue;
        numberOfLevels = std::max(
            numberOfLevels, static_cast<uint32_t>(graph.getVertex(vIndex).level+1)
        );
    }

    SparseArray<uint32_t> verticesPerLevelCountsForColour(numberOfLevels, 0);
    for (uint32_t vIndex : colourNode.verticesOfColour) {
        if (data_structures::shouldSkipVertex(graph, vIndex)) continue;
        ++verticesPerLevelCountsForColour[graph.getVertex(vIndex).level];
    }

    uint32_t maxVertexCountOnASingleLevel = 0;
    for (uint32_t i=0; i<numberOfLevels; ++i) {
        maxVertexCountOnASingleLevel = std::max(
            maxVertexCountOnASingleLevel, 
            verticesPerLevelCountsForColour.dataAtOr(i, 0)
        );
    }

    return maxVertexCountOnASingleLevel;
}


void LayoutDrawer::findEpsilonsForColourRoots(
    // SparseArray<double>& epsilonsForVertices, 
    std::optional<std::reference_wrapper<ColourHierarchyNode>> optColourNode
) {

    auto& colourNode = optColourNode.has_value()
        ? optColourNode.value().get()
        : *m_rootColourNode;
        
    for (auto& colourNodeChildPtr : colourNode.childrenPtrs) {
        findEpsilonsForColourRoots(std::ref(*colourNodeChildPtr));
    }
    if (colourNode.verticesOfColour.size() == 0) return;

    if (colourNode.parent != nullptr && !colourNode.verticesOfColour.empty()) {
        uint32_t colourRootIndex = colourRootOf(colourNode);
        double epsilon = m_algorithmParams.epsilonForColourRootCalculator(
            findMaxWidthForColourSubgraphNotNested(colourRootIndex)
        );
        double childrenEpsilonSum = 0;
        for (auto& colourNodeChild : colourNode.childrenPtrs) {
            if (colourNodeChild->verticesOfColour.size() == 0) continue;
            childrenEpsilonSum += m_epsilonsForVertices[colourRootOf(*colourNodeChild)];
        }
        m_epsilonsForVertices[colourRootIndex] = std::max(
            epsilon, childrenEpsilonSum + (std::max(
                int64_t(0), static_cast<int64_t>(colourNode.childrenPtrs.size()) - 1
            ) * m_algorithmParams.nestedColourChildPadding
        ));
    }
}


double LayoutDrawer::findLayoutForColouredSubgraph(
    const ArrayOfArraysInterface<uint32_t>& verticesPerLevelForColour, 
    const std::pair<double, double>& startingPositionForColourRoot, 
    const std::pair<double, double>& boxBounds
) {

    auto& graph = *m_graph;
    uint32_t colour = graph.getVertexColour(
        const_cast<ArrayOfArraysInterface<uint32_t>&>(
            verticesPerLevelForColour
        ).getNestedArrayView(0)[0]
    );

    logging::log_debug([&] {
        return
            "Finding layout for coloured subgraph (colour = " + std::to_string(colour)
            + " in graph" + (m_optLogGraphId.has_value() ? (" with id = " + m_optLogGraphId.value()) : "")
            + ", starting position for colour root = (" + std::to_string(startingPositionForColourRoot.first) 
            + ", " + std::to_string(startingPositionForColourRoot.second) + "), box bounds along x axis: ("
            + std::to_string(boxBounds.first) + ", " + std::to_string(boxBounds.second) + ")...";
    });

    findInitialLayoutForColouredSubgraph(
        const_cast<ArrayOfArraysInterface<uint32_t>&>(verticesPerLevelForColour), 
        startingPositionForColourRoot, boxBounds
    ); 

    logging::log_trace([&] {
        return
            "Found initial layout for subgraph (colour = " + std::to_string(colour)
            + " for graph" + (m_optLogGraphId.has_value() ? (" with id = " + m_optLogGraphId.value()) : "")
            + ").";
    });

    return boxBounds.second;
}


std::vector<uint32_t> LayoutDrawer::findNestedColourOrder() const {
    std::vector<uint32_t> colourOrder;
    colourOrder.reserve(m_maxColour);
    for (uint32_t colour = 1; colour <= m_maxColour; ++colour) {
        colourOrder.emplace_back(colour);
    }

    std::vector<std::optional<uint32_t>> firstChildLevels(m_maxColour + 1);
    const auto& graph = *m_graph;
    const auto firstChildLevel = [&graph, &firstChildLevels](
        const ColourHierarchyNode& node, uint32_t colour
    ) {
        auto& cachedLevel = firstChildLevels[colour];
        if (!cachedLevel) {
            uint32_t level = std::numeric_limits<uint32_t>::max();
            for (const auto& child : node.childrenPtrs) {
                if (child->verticesOfColour.empty()) continue;
                const auto& rootVertex = graph.getVertex(child->verticesOfColour.front());
                level = std::min(level, static_cast<uint32_t>(rootVertex.level));
            }
            cachedLevel = level;
        }
        return *cachedLevel;
    };

    std::sort(colourOrder.begin(), colourOrder.end(), [this, &firstChildLevel](uint32_t left, uint32_t right) {
        const auto& leftNode = *m_colourNodesPtrs[left];
        const auto& rightNode = *m_colourNodesPtrs[right];
        const bool leftIsLeaf = leftNode.childrenPtrs.empty();
        const bool rightIsLeaf = rightNode.childrenPtrs.empty();
        if (leftIsLeaf && rightIsLeaf) return left < right;
        if (leftIsLeaf != rightIsLeaf) return leftIsLeaf;

        const auto leftLevel = firstChildLevel(leftNode, left);
        const auto rightLevel = firstChildLevel(rightNode, right);
        return leftLevel < rightLevel;
    });
    return colourOrder;
}


void LayoutDrawer::drawNestedColourSubgraphs(const std::vector<uint32_t>& colourOrder) {
    uint32_t n = colourOrder.size();
    const auto& graph = *m_graph;

    std::string colourOrderStr = "<";
    for (uint32_t colour : colourOrder) {
        if (colourOrderStr.size() > 1) colourOrderStr += ", ";
        colourOrderStr += std::to_string(colour);
    }
    colourOrderStr += ">";
    
    logging::log_debug([&] {
        return
            "Colour ordering in drawing nested for graph" +
            std::string(m_optLogGraphId.has_value() ? " with id = " + m_optLogGraphId.value() : "") +
            ": " + colourOrderStr + ".";
    });
    
    for (uint32_t i=0; i<n; ++i) {
        auto colourNodeI = m_colourNodesPtrs[colourOrder[i]];
        if (colourNodeI->childrenPtrs.empty()) continue;
        uint32_t colourI = colourNodeI->colour;
        logging::log_trace([&] { return "Now logging " + std::to_string(colourOrder[i]) + "..."; });

        double maxAbsDistanceAlongXAxis = 0;
        double nestedLeftBoxBound = m_colourSubgraphsXBoxBounds[colourI].first;
        for (const auto& childNodePtr : colourNodeI->childrenPtrs) {
            if (childNodePtr->verticesOfColour.empty()) continue;
            uint32_t childColourRootIndex = colourRootOf(*childNodePtr);
            double childSubboxWidth = m_epsilonsForVertices.dataAtOrDefault(childColourRootIndex);
            double nestedRightBoxBound = nestedLeftBoxBound + childSubboxWidth;
            double colourRootXPostion = (nestedLeftBoxBound + nestedRightBoxBound) * 0.5;
            auto Nrcr = graph.NR(childColourRootIndex);

            for (uint32_t wIndex : Nrcr) {
                if (graph.getVertexColour(wIndex) != colourI) continue;
                maxAbsDistanceAlongXAxis = std::max(
                    maxAbsDistanceAlongXAxis, 
                    std::abs(m_layoutPositions[wIndex].first - colourRootXPostion)
                );
            }

            nestedLeftBoxBound = nestedRightBoxBound + m_algorithmParams.nestedColourChildPadding;
        }

        double standarizedH = m_colourSubgraphsLargestYCoords[colourI] + std::max(
           (m_algorithmParams.baseVerexWeight * m_algorithmParams.gAcceleration) / (m_algorithmParams.kInitialLayoutCoeff * 1.0), 
            maxAbsDistanceAlongXAxis * m_algorithmParams.minDistanceBetweenLevelsCoeff
        );

        nestedLeftBoxBound = m_colourSubgraphsXBoxBounds[colourI].first;
        for (const auto& childNodePtr : colourNodeI->childrenPtrs) {
            if (childNodePtr->verticesOfColour.empty()) continue;
            uint32_t childColourRootIndex = colourRootOf(*childNodePtr);
            double childSubboxWidth = m_epsilonsForVertices.dataAtOrDefault(childColourRootIndex);
            double nestedRightBoxBound = nestedLeftBoxBound + childSubboxWidth;
            double colourRootXPostion = (nestedLeftBoxBound + nestedRightBoxBound) * 0.5;
            auto Nrcr = graph.NR(childColourRootIndex);

            ArrayOfArrays<uint32_t> verticesPerLevelForNestedColour = graph_preprocessing::findVerticesPerLevels(
                childNodePtr->verticesOfColour, graph
            );
            findLayoutForColouredSubgraph(
                verticesPerLevelForNestedColour, {colourRootXPostion, standarizedH}, 
                {nestedLeftBoxBound, nestedRightBoxBound}
            );

            nestedLeftBoxBound = nestedRightBoxBound + m_algorithmParams.nestedColourChildPadding;
        }        
    }

}


void LayoutDrawer::fixUpwardPointingEdgesInColourNodeChildren(const ColourHierarchyNode& colourNode) {
    if (colourNode.childrenPtrs.size() <= 1) return;
    auto& graph = *m_graph;
    uint32_t minSiblingColour = colourNode.childrenPtrs.front()->colour;
    uint32_t maxSiblingColour = colourNode.childrenPtrs.back()->colour;
    const static double sinMinReqAngle = std::sin(m_algorithmParams.minRequiredEdgeAngleRequriedRad);

    std::vector<std::pair<uint32_t, uint32_t>> intercolourEdgesToInspect;
    for (const auto& childNodePtr : colourNode.childrenPtrs) {
        const auto& childNode = *childNodePtr;
        uint32_t childColour = childNode.colour;
        uint32_t m = childNode.verticesOfColour.size();

        for (uint32_t i=0; i<m; ++i) {
            uint32_t uIndex = childNode.verticesOfColour[i];
            auto Nu = graph.N(uIndex);

            for (uint32_t vIndex : Nu) {
                uint32_t vColour = graph.getVertexColour(vIndex);
                if (vColour == childColour) continue;
                else if (vColour >= minSiblingColour && vColour <= maxSiblingColour) {
                    intercolourEdgesToInspect.emplace_back(uIndex, vIndex);
                }
            }
        }
    }

    // TODO: Decide if the array should be sorted by levels or by y coordinates
    // (both in increasing manner)
    std::sort(
        intercolourEdgesToInspect.begin(), intercolourEdgesToInspect.end(), 
        [&graph](const auto& p1, const auto& p2) -> bool {
            const auto vLevelP1 = graph.getVertex(p1.second).level;
            const auto vLevelP2 = graph.getVertex(p2.second).level;
            return (vLevelP1 < vLevelP2); // This or the other way around?
        }
    );

    double yAdd;
    for (const auto& [uIndex, vIndex] : intercolourEdgesToInspect) {
        const std::pair<double, double>& uPosition = m_layoutPositions[uIndex];
        const std::pair<double, double>& vPosition = m_layoutPositions[vIndex];

        double d = utils::cartesian_distance(uPosition, vPosition);
        double absYDiff = std::abs(uPosition.second - vPosition.second);
        double sinAlpha = std::sin(absYDiff / d);
        double alpha = std::asin(sinAlpha);

        if (uPosition.second > vPosition.second || alpha < m_algorithmParams.minRequiredEdgeAngleRequriedRad) {
            if (uPosition.second > vPosition.second) {
                yAdd = d * sinMinReqAngle + absYDiff;
            } else if (alpha < m_algorithmParams.minRequiredEdgeAngleRequriedRad) {
                yAdd = d * sinMinReqAngle - absYDiff;
            }
            uint32_t vLevel = graph.getVertex(vIndex).level;
            uint32_t vColour = graph.getVertexColour(vIndex);
            const auto& vColourNode = *m_colourNodesPtrs[vColour];
            uint32_t m = vColourNode.verticesOfColour.size();
            for (uint32_t j=m_firstVertexOfColourForLevelMarkers.dataAtOr(vColour, vLevel, m); j<m; ++j) {
                uint32_t xIndex = vColourNode.verticesOfColour[j];
                m_layoutPositions[xIndex].second += yAdd;
            } 
        }
    }
}


void LayoutDrawer::adjustAllYCoordinatesToSatisifyDownwardFlow() {
    auto& graph = *m_graph;
    uint32_t n = graph.getVertexCount();

    for (uint32_t uIndex=0; uIndex<n; ++uIndex) {
        uint32_t uLevel = graph.getVertex(uIndex).level;
        m_maxYCoordForALevel[uLevel] = std::max(
            m_maxYCoordForALevel[uLevel], m_layoutPositions[uIndex].second
        );
    }

    uint32_t numberOfLevels = m_maxYCoordForALevel.size();
    double avgYCoordDiffK;
    for (uint32_t k=1; k<numberOfLevels; ++k) {    
        if (m_termCountForLevels[k] == 0) {
            avgYCoordDiffK = m_algorithmParams.minRequiredDistanceBetweenAdjacentLevels;;
        } else {
            avgYCoordDiffK = static_cast<double>(std::min(
                m_cumYCoordDiffForLevels[k] / static_cast<long double>(m_termCountForLevels[k]),
                static_cast<long double>(std::numeric_limits<double>::max())
            ));
            avgYCoordDiffK = std::max(
                avgYCoordDiffK, m_algorithmParams.minRequiredDistanceBetweenAdjacentLevels
            );
        }
        m_maxYCoordForALevel[k] = std::max(
            m_maxYCoordForALevel[k-1] + avgYCoordDiffK, m_maxYCoordForALevel[k]
        );
    }

    for (uint32_t uIndex=0; uIndex<n; ++uIndex) {
        if (graph.getVertexColour(uIndex) == 0) continue; // Do not change y coord of uncoloured verticess
        m_layoutPositions[uIndex].second = std::max(
            m_layoutPositions[uIndex].second, 
            m_maxYCoordForALevel[graph.getVertex(uIndex).level]
        );
    }
}


std::vector<double> LayoutDrawer::predictYCoordsPerLevel(
    size_t levelCount, double startingY, double widthDivSqrt2
) const {
    std::vector<double> predictedYCoords;
    predictedYCoords.reserve(levelCount);
    predictedYCoords.emplace_back(startingY);
    const double minStepFromWeight = m_algorithmParams.gAcceleration * (
        m_algorithmParams.baseVerexWeight / m_algorithmParams.kInitialLayoutCoeff
    );
    const double minStepFromWidth = widthDivSqrt2 * m_algorithmParams.nextLevelDownCoeffForPredicted;
    const double step = std::max(minStepFromWeight, minStepFromWidth);
    for (size_t level = 1; level < levelCount; ++level) {
        predictedYCoords.emplace_back(predictedYCoords.back() + step);
    }
    return predictedYCoords;
}


void LayoutDrawer::sortLevelByColourBackEdgeCount(LevelView& levelVertices, uint32_t colour) const {
    const auto& graph = *m_graph;
    const auto countParentsOfColour = [&graph, colour](uint32_t vIndex) {
        uint32_t parentsOfColour = 0;
        for (uint32_t wIndex : graph.NR(vIndex)) {
            if (graph.getVertexColour(wIndex) == colour) ++parentsOfColour;
        }
        return parentsOfColour;
    };

    // TODO: Add multithreading to sorting (i.e. std::execution flag).
    std::sort(
        levelVertices.begin(), levelVertices.end(),
        [&countParentsOfColour](uint32_t aIndex, uint32_t bIndex) -> bool {
            return countParentsOfColour(aIndex) > countParentsOfColour(bIndex);
        }
    );
}


bool LayoutDrawer::shouldSkipNoiseForVertex(
    uint32_t vIndex, uint32_t vLevel, uint32_t colour, const FCollection& FCollectionV
) const {
    if (FCollectionV.FcsVertexIndices.empty()) return false;

    try {
        for (uint32_t FcsVertexIndex : FCollectionV.FcsVertexIndices) {
            const auto& FcsVertexP = m_lastFpIndices[FcsVertexIndex];
            if (FcsVertexP.first != colour) {
                // Should never happen, but better safe than sorry
                throw std::runtime_error{
                    "Layout Drawer error: invalid Fcs added FCollectionV"
                };
            }
            if (m_graph->getVertex(FcsVertexIndex).level != vLevel
                || FcsVertexP.second != FCollectionV.FpVertexIndices) {

                return false;
            }
        }
    } catch (const std::runtime_error& e) {
        logging::log_warning([&] {
            return
                "Got the following error when attempting to check Fp consistency for vertex " +
                std::to_string(vIndex) + ": " + e.what();
        });
        return false;
    }

    logging::log_trace_v([&] {
        return "Will skip adding noise for vertex " + std::to_string(vIndex) + ".";
    });
    return true;
}


double LayoutDrawer::findXPositionForVertex(
    uint32_t vIndex, uint32_t vLevel, const FCollection& FCollectionV,
    bool skipAddingNoise, const std::pair<double, double>& boxBounds, double boxWidth
) const {
    const auto [leftBoxBound, rightBoxBound] = boxBounds;
    const auto clampToBox = [leftBoxBound, rightBoxBound](double positionX) {
        return std::max(leftBoxBound, std::min(rightBoxBound, positionX));
    };

    if (FCollectionV.empty()) {
        const double FInterspringX = m_cumFInterspring.dataAtOr(vIndex, {0, 0}).first;
        return clampToBox((boxWidth - m_algorithmParams.marginPadding) * signum(FInterspringX));
    }
    if (skipAddingNoise) {
        return m_layoutPositions[FCollectionV.FcsVertexIndices.front()].first + 1e-12;
    }
    return clampToBox(
        findPositionXThatMinimizesFCollection(FCollectionV, vLevel)
        + m_cumFInterspring.dataAtOr(vIndex, {0, 0}).first
    );
}


void LayoutDrawer::spreadLevelAlongXAxis(
    LevelView& levelVertices, const std::pair<double, double>& boxBounds,
    double boxWidth, uint32_t colour, size_t level
) {
    const size_t levelSize = levelVertices.size();
    if (levelSize < 2) return;

    std::vector<std::pair<uint32_t, double>> levelXPositions;
    levelXPositions.reserve(levelSize);
    for (uint32_t vIndex : levelVertices) {
        levelXPositions.emplace_back(vIndex, m_layoutPositions[vIndex].first);
    }
    std::sort(
        levelXPositions.begin(), levelXPositions.end(),
        [](const auto& a, const auto& b) -> bool { return a.second < b.second; }
    );

    const auto describeMove = [this, colour, level] {
        return
            "Moving elements to the interval for colour " + std::to_string(colour) +
            " at level " + std::to_string(level) + " in graph" +
            std::string(m_optLogGraphId.has_value() ? " with id " + m_optLogGraphId.value() : "") + "...";
    };
    logging::log_trace(describeMove);
    moveElementsToTheInterval(boxBounds, levelXPositions);
    logging::log_debug(describeMove);

    // TODO: Make sure there no colour subgraph overlaps when having recursive colours
    const double gapEpsilon = (0.5 * boxWidth) / (levelSize - 1);
    createGapsAlongXAxisBetweenVertices(levelXPositions, boxBounds, gapEpsilon);
    for (const auto& [vIndex, newVPositionX] : levelXPositions) {
        m_layoutPositions[vIndex].first = newVPositionX;
    }
}


double LayoutDrawer::findMaxParentChildXDistanceInLevel(
    const LevelView& levelVertices, uint32_t colour, size_t level
) const {
    const auto& graph = *m_graph;
    double maxDistance = 0;
    const size_t levelSize = levelVertices.size();
    for (size_t i = 0; i < levelSize; ++i) {
        const uint32_t vIndex = levelVertices[i];
        for (uint32_t uIndex : graph.NR(vIndex)) {
            if (graph.getVertexColour(uIndex) != colour) continue;
            const double newDiff =
                std::abs(m_layoutPositions[vIndex].first - m_layoutPositions[uIndex].first);
            // The colour test is a debugging guard left behind; see the header warning.
            if (colour == 3 && newDiff > maxDistance) {
                logging::log_trace_v([&] {
                    return
                        "Updating max diff along x axis for colour = " + std::to_string(colour) + ", level = " +
                        std::to_string(level) + " (|" + std::to_string(vIndex) + ".x - " +
                        std::to_string(uIndex) + ".x| = " + std::to_string(newDiff) + ", vColour = " +
                        std::to_string(graph.getVertexColour(vIndex)) + ", uColour = " +
                        std::to_string(graph.getVertexColour(uIndex)) + ".";
                });
                maxDistance = newDiff;
            }
        }
    }

    logging::log_trace([&] {
        return
            "Max distance along x axis between child and parent for colour " +
            std::to_string(colour) + ", level " + std::to_string(level) +
            " for graph " +
            (m_optLogGraphId.has_value() ? " with id = " + m_optLogGraphId.value() + " " : "") +
            " is " + std::to_string(maxDistance) + ".";
    });
    return maxDistance;
}


void LayoutDrawer::assignYCoordsForLevel(
    const LevelView& levelVertices, uint32_t colour, size_t level,
    const std::vector<double>& predictedYCoords, double maxParentChildXDistance,
    double& largestYCoord
) {
    const auto& graph = *m_graph;
    const size_t levelSize = levelVertices.size();
    for (size_t i = 0; i < levelSize; ++i) {
        const uint32_t vIndex = levelVertices[i];

        uint32_t numberOfColourChildrenOfV = 0;
        for (uint32_t uIndex : graph.N(vIndex)) {
            if (graph.getVertexColour(uIndex) != colour) continue;
            ++numberOfColourChildrenOfV;
        }
        const double weightV = m_algorithmParams.baseVerexWeight
            + m_algorithmParams.addWeightFromChildrenCoeff
                * static_cast<double>(numberOfColourChildrenOfV);

        double lowestParentY = std::numeric_limits<double>::min();
        uint32_t numberOfColourParentsOfV = 0;
        for (uint32_t uIndex : graph.NR(vIndex)) {
            if (graph.getVertexColour(uIndex) != colour) continue;
            lowestParentY = std::max(lowestParentY, m_layoutPositions[uIndex].second);
            ++numberOfColourParentsOfV;
        }
        // Reads out of bounds when level is zero; see the header warning.
        if (numberOfColourParentsOfV == 0) lowestParentY = predictedYCoords[level-1];

        const double d = 1.0
            + m_algorithmParams.pullUpCoeff * static_cast<double>(numberOfColourParentsOfV);
        const double vPositionY = lowestParentY + std::max(
            m_algorithmParams.minDistanceBetweenLevelsCoeff * maxParentChildXDistance * (weightV / d),
            (weightV * m_algorithmParams.gAcceleration) / (m_algorithmParams.kInitialLayoutCoeff * d)
        );
        m_layoutPositions[vIndex].second = vPositionY;
        m_cumYCoordDiffForLevels[level] += (vPositionY - lowestParentY);
        ++m_termCountForLevels[level];
        largestYCoord = std::max(largestYCoord, vPositionY);
    }
}


void LayoutDrawer::findInitialLayoutForColouredSubgraph(
    ArrayOfArraysInterface<uint32_t>& verticesPerLevelForColour, 
    std::pair<double, double> startingPositionForColourRoot, 
    const std::pair<double, double>& boxBounds
) {
    // Difference from initial version in python - every coloured subgraph has exactly one colour root
    const size_t levelCount = verticesPerLevelForColour.getNumberOfNestedArrays();
    size_t k = findFirstNonEmptyLevel(verticesPerLevelForColour);
    // Should never happen, but the loop below assumes at least one non empty level.
    if (k == levelCount) return;

    auto& graph = *m_graph;
    auto Vk = verticesPerLevelForColour.getNestedArrayView(k);
    const uint32_t colour = graph.getVertexColour(Vk[0]);
    m_colourSubgraphsXBoxBounds[colour] = boxBounds;

    // A colour whose lowest level holds several vertices gets a shared root to hang them off.
    const bool artificialColourRootAdded = Vk.size() != 1;
    if (artificialColourRootAdded) {
        const uint32_t artificialRootIndex = graph.getVertexCount();
        graph.addNewVertex();
        for (uint32_t vIndex : Vk) {
            graph.addNewEdge(artificialRootIndex, vIndex);
        }
        m_layoutPositions.emplace_back(startingPositionForColourRoot);
    } else {
        ++k;
        m_layoutPositions[Vk[0]] = startingPositionForColourRoot;
    }

    double largestYCoord = startingPositionForColourRoot.second;
    const auto [leftBoxBound, rightBoxBound] = boxBounds;
    const double W = rightBoxBound - leftBoxBound;
    static const double sqrt2 = std::sqrt(2.0);

    // TODO: Consider if should trim trailing zero levels
    // (probably not really because that is already taken care of elsewhere).
    const std::vector<double> predictedYCoords =
        predictYCoordsPerLevel(levelCount, startingPositionForColourRoot.second, W / sqrt2);

    std::random_device rd;
    std::mt19937 rng(rd());

    while (k < levelCount) {
        Vk = verticesPerLevelForColour.getNestedArrayView(k);
        const size_t nk = Vk.size();
        BucketifiedLineSegment<uint32_t, 
            OnePairFieldArrayWrapper<double, double, double, 1>&, 
        size_t> xPositionsBucketifiedK(
            leftBoxBound, rightBoxBound, m_algorithmParams.numberOfBucketsCalculator(nk), 
            *m_layoutXPositionsWrapperPtr
        );

        sortLevelByColourBackEdgeCount(Vk, colour);

        // TODO: Find a more optimal way of storing already drawn indices.
        std::unordered_set<uint32_t> alreadyDrawnInVk;
        for (size_t i = 0; i < nk; ++i) {
            const uint32_t vIndex = Vk[i];
            const uint32_t vLevel = graph.getVertex(vIndex).level;
            // TODO: Optimize function call by precomputing W / m_algorithmParams.sCoeff
            logging::log_trace_vv([&] {
                return
                    "Building FCollection and preparing to find xOpt for vertice " +
                    std::to_string(vIndex) + " at level " + std::to_string(vLevel) + 
                    " in the graph" + std::string(m_optLogGraphId.has_value() ? " with id " + m_optLogGraphId.value() : "") +
                    "...";
            });
            auto FCollectionV = buildFCollectionForVertex(
                vIndex, alreadyDrawnInVk, W / (nk * m_algorithmParams.sCoeff)
            );

            const bool skipAddingNoise = !FCollectionV.empty()
                && shouldSkipNoiseForVertex(vIndex, vLevel, colour, FCollectionV);
            double vPositionX = findXPositionForVertex(
                vIndex, vLevel, FCollectionV, skipAddingNoise, boxBounds, W
            );
            logging::log_trace_vv([&] {
                return
                    "Found xOpt for vertice " +
                    std::to_string(vIndex) + " at level " + std::to_string(vLevel) + 
                    " in the graph" + std::string(m_optLogGraphId.has_value() ? " with id " + m_optLogGraphId.value() : "") +
                    ", it is as follows: " + std::to_string(vPositionX) + ".";
            });

            logging::log_trace_vv([&] {
                return
                    "Adding noise to xOpt for vertice " +
                    std::to_string(vIndex) + " at level " + std::to_string(vLevel) + 
                    " in the graph" + std::string(m_optLogGraphId.has_value() ? " with id " + m_optLogGraphId.value() : "") +
                    "...";
            });
            const uint32_t m = static_cast<uint32_t>(FCollectionV.size());
            if (m != 0 && !skipAddingNoise) {
                const double maxNoiseEpsilonM = m_algorithmParams.maxNoiseEpsilonCalculator(m, W);
                std::uniform_real_distribution<double> dist(-maxNoiseEpsilonM, maxNoiseEpsilonM);
                const double noise = dist(rng);
                moveVerticeFromXOptBasedOnNoise(vPositionX, noise, xPositionsBucketifiedK);
                vPositionX += noise;
            }

            m_layoutPositions[vIndex] = {vPositionX, 0};
            alreadyDrawnInVk.emplace(vIndex);
            m_lastFpIndices[vIndex] = {colour, FCollectionV.extractFpVertexIndices()};

            logging::log_trace_vv([&] {
                return
                    "Added noise to xOpt for vertice " +
                    std::to_string(vIndex) + " at level " + std::to_string(vLevel) + 
                    " in the graph" + std::string(m_optLogGraphId.has_value() ? " with id " + m_optLogGraphId.value() : "") +
                    ", noisy xOpt is as follows: " + std::to_string(vPositionX) + ", also marked vertice as already drawn.";
            });
        }

        spreadLevelAlongXAxis(Vk, boxBounds, W, colour, k);
        const double maxParentChildXDistance =
            findMaxParentChildXDistanceInLevel(Vk, colour, k);
        assignYCoordsForLevel(
            Vk, colour, k, predictedYCoords, maxParentChildXDistance, largestYCoord
        );

        ++k;
    }

    m_colourSubgraphsLargestYCoords[colour] = largestYCoord;
    m_colourSubgraphAlreadyDrawn[colour] = true;
    if (artificialColourRootAdded) {
        m_layoutPositions.pop_back();
        m_graph->removeLastNVertices(1);
    }
}


void LayoutDrawer::moveVerticeFromXOptBasedOnNoise(
    double xOpt, double noise, 
    BucketifiedLineSegment<
        uint32_t, OnePairFieldArrayWrapper<double, double, double, 1>&, size_t
    >& xPositionsBucketified
) {

    double xOptNoisy = xOpt + noise;
    double intervalBegin = std::min(xOpt, xOptNoisy);
    double intervalEnd = std::max(xOpt, xOptNoisy);
    logging::log_trace_vv([&] {
        return
            "Will move elements from interval (" + std::to_string(intervalBegin) + 
            ", " + std::to_string(intervalEnd) + ")...";
    });

    auto XOptToOptNoisy = xPositionsBucketified.getElementsBetween(intervalBegin, intervalEnd);
    double deltaCoeff = m_algorithmParams.randomDeltaNoiseCoeffCalculator();

    double d = 0;
    std::vector<double> absPushDistances;
    size_t n = XOptToOptNoisy.size();
    absPushDistances.reserve(n);
    for (size_t i=0; i<n; ++i) {
        uint32_t vIndex = XOptToOptNoisy[i];
        absPushDistances.emplace_back(std::abs(xOpt - m_layoutPositions[vIndex].first) * deltaCoeff);
        d = std::max(d, absPushDistances.back());
    }

    moveAllVerticesInXRangeToNewXRange(
        std::make_pair(intervalBegin, intervalEnd), xOptNoisy, 
        (xOptNoisy > xOpt ? 1 : -1), xOpt, deltaCoeff, 
        xPositionsBucketified, std::ref(XOptToOptNoisy)
    );

    if (xOptNoisy > xOpt) {
        for (size_t i=0; i<n; ++i) {
            uint32_t vIndex = XOptToOptNoisy[i];
            xPositionsBucketified.moveElementToBucketForPosition(vIndex, xOptNoisy + absPushDistances[i]);
        }
    } else {
        for (size_t i=0; i<n; ++i) {
            uint32_t vIndex = XOptToOptNoisy[i];
            xPositionsBucketified.moveElementToBucketForPosition(vIndex, xOptNoisy - absPushDistances[i]);
        }
    }
}


void LayoutDrawer::moveAllVerticesInXRangeToNewXRange(
    const std::pair<double, double>& baseXRange, double newXRangeBorder, 
    int8_t otherBorderInfSign, double moveDistanceFunctionSubtrahend, double moveDistanceFunctionCoeff, 
    BucketifiedLineSegment<
        uint32_t, OnePairFieldArrayWrapper<double, double, double, 1>&, size_t
    >& xPositionsBucketified, 
    std::optional<std::reference_wrapper<std::vector<uint32_t>>> precomputedVerticesInXRangeIndices
) {
    logging::log_trace_vv([&] {
        return
            "Will move elements from interval (" + std::to_string(baseXRange.first) + 
            ", " + std::to_string(baseXRange.second) + ") to a new interval with borders " +
            (otherBorderInfSign == 1 ? std::string(std::to_string(newXRangeBorder) + ", inf)") : std::string("(-inf, " + std::to_string(newXRangeBorder))) + 
            ".";
    });

    std::vector<uint32_t> verticesInXRangeIndices;
    if (!precomputedVerticesInXRangeIndices.has_value()) {
        verticesInXRangeIndices = xPositionsBucketified.getElementsBetween(baseXRange.first, baseXRange.second);
        precomputedVerticesInXRangeIndices = std::ref(verticesInXRangeIndices);
    }
    std::vector<uint32_t>& verticesInXRangeIndicesRef = precomputedVerticesInXRangeIndices.value().get();
    if (verticesInXRangeIndicesRef.empty()) return;
    double d = 0;
    size_t n = verticesInXRangeIndicesRef.size();
    std::vector<double> pushDistances;
    pushDistances.reserve(n);

    for (size_t i=0; i<n; ++i) {
        uint32_t vIndex = verticesInXRangeIndicesRef[i];
        pushDistances.emplace_back(
            (m_layoutPositions[vIndex].first - moveDistanceFunctionSubtrahend) * moveDistanceFunctionCoeff
        );
        d = std::max(d, std::abs(pushDistances.back()));
    }
    
    moveAllVerticesInXRangeToNewXRange(
        (otherBorderInfSign == 1 
            ? std::make_pair(newXRangeBorder, newXRangeBorder+d) 
            : std::make_pair(newXRangeBorder-d, newXRangeBorder)
        ),  (otherBorderInfSign == 1 ? newXRangeBorder+d : newXRangeBorder-d), 
        otherBorderInfSign, newXRangeBorder, moveDistanceFunctionCoeff, xPositionsBucketified
    );

    for (size_t i=0; i<n; ++i) {
        uint32_t vIndex = verticesInXRangeIndicesRef[i];
        xPositionsBucketified.moveElementToBucketForPosition(vIndex, newXRangeBorder + pushDistances[i]);
    }
}


LayoutDrawer::FCollection LayoutDrawer::buildFCollectionForVertex(
    uint32_t uIndex, const std::unordered_set<uint32_t>& alreadyDrawnVerticesSet, double wPrim
) {

    auto& graph = *m_graph;
    uint32_t colour = graph.getVertexColour(uIndex);
    uint32_t uLevel = graph.getVertex(uIndex).level;
    FCollection FCollectionV;

    std::unordered_set<uint32_t> uBackEdgesIndices;
    auto Nru = graph.NR(uIndex);
    for (uint32_t wIndex : Nru) {
        if (graph.getVertexColour(wIndex) != colour) continue;
        FCollectionV.emplace_back_fp(
            std::move(buildF(wIndex, uLevel, wPrim * m_algorithmParams.sCoeff)), 
            wIndex
        );
        uBackEdgesIndices.emplace(wIndex);
    }

    auto Nu = graph.N(uIndex);
    for (uint32_t vIndex : Nu) {
        auto Nrv = graph.NR(vIndex);
        for (uint32_t wIndex : Nrv) {
            if (uIndex == wIndex || graph.getVertexColour(wIndex) != colour
                || uBackEdgesIndices.find(wIndex) != uBackEdgesIndices.end()) continue;
            if (const auto& w = graph.getVertex(wIndex);
                w.level < uLevel
                || (w.level == uLevel
                    && alreadyDrawnVerticesSet.find(wIndex) != alreadyDrawnVerticesSet.end())) {

                FCollectionV.emplace_back_fcs(
                    std::move(buildF(wIndex, uLevel, wPrim * m_algorithmParams.sCoeff)),
                    wIndex
                );
            }    
        }
    }

    return FCollectionV;
}


std::unique_ptr<LayoutDrawer::F> LayoutDrawer::buildF(
    uint32_t vIndex, uint32_t k, double s
) const {

    const auto& graph = *m_graph;
    const auto& v = graph.getVertex(vIndex);
    if (v.level == k) {

        return std::make_unique<Fcs>(
            v, m_layoutPositions[vIndex].first, m_algorithmParams.defaultAlphaP
        );
    }

    const auto Nv = graph.N(vIndex);
    uint32_t childrenDeeperThanK = 0;
    for (uint32_t uIndex : Nv) {
        if (graph.getVertex(uIndex).level > k) {
            ++childrenDeeperThanK;
        }
    }

    return std::make_unique<Fp>(
        v, m_layoutPositions[vIndex].first, 
        m_algorithmParams.defaultAlphaP, m_algorithmParams.defaultBetaP, 
        static_cast<double>(childrenDeeperThanK) * s * 0.5 // I don't remember what 0.5 meant
    );
}


double LayoutDrawer::findPositionXThatMinimizesFCollection(
    const std::vector<std::unique_ptr<F>>& FCollection, uint32_t k
) const {

    std::vector<double> xValuesToCheck;
    // TODO: Find better estimate for minimum required size for xValuesToCheck
    xValuesToCheck.reserve(FCollection.size() * 3);   

    size_t n = FCollection.size();
    for (size_t i=0; i<n; ++i) {
        const auto&& potentialMinimaForFi = FCollection[i]->getPotentialMinima();
        if (const auto* castedToArray1 = std::get_if<const std::array<double, 1>>(&potentialMinimaForFi);
            castedToArray1 != nullptr) {

            xValuesToCheck.emplace_back(castedToArray1->operator[](0));
        } else {
            const auto& castedToArray3 = std::get<const std::array<double, 3>>(potentialMinimaForFi);
            xValuesToCheck.emplace_back(castedToArray3[0]);
            xValuesToCheck.emplace_back(castedToArray3[1]);
            xValuesToCheck.emplace_back(castedToArray3[2]);
        }
    }

    // TODO: Optimize sorting with concurrentcy from std::execution
    std::sort(xValuesToCheck.begin(), xValuesToCheck.end(), std::less<double>{});
    double minVal = std::numeric_limits<double>::max();
    std::optional<double> xArgmin = std::nullopt;

    size_t m = xValuesToCheck.size();
    for (size_t i=0; i<m; ++i) {
        double pointI = xValuesToCheck[i];
        double valForPointI = 0;
        for (size_t j=0; j<n; ++j) {
            valForPointI += FCollection[j]->operator()(pointI, k);
        }

        if (valForPointI < minVal) {
            minVal = valForPointI;
            xArgmin = pointI;
        }
    }

    if (!xArgmin.has_value()) {
        throw std::runtime_error{
            "Layout Drawer error: found no minima for F collection"
        };
    }

    return xArgmin.value();
}


void LayoutDrawer::moveElementsToTheInterval(
    const std::pair<double, double>& intervalBounds, 
    std::vector<std::pair<uint32_t, double>>& VkVerticesXPositions
) const {

    auto&& [leftBoxBound, rightBoxBound] = intervalBounds;
    uint32_t n = VkVerticesXPositions.size();
    for (uint32_t i=0; i<n; ++i) {
        if (VkVerticesXPositions[i].second >= leftBoxBound) break;
        VkVerticesXPositions[i].second = leftBoxBound;
    }

    uint32_t i = n-1;
    while (true) {
        if (VkVerticesXPositions[i].second <= rightBoxBound) break;
        VkVerticesXPositions[i].second = rightBoxBound; 
        if (i == 0) break;
        --i;
    }
}


void LayoutDrawer::createGapsAlongXAxisBetweenVertices(
    std::vector<std::pair<uint32_t, double>>& VkVerticesXPositions,
    const std::pair<double, double>& boxBounds, double gapEpsilon
) {

    size_t n = VkVerticesXPositions.size();
    if (n == 0) return;
    const auto [leftBoxBound, rightBoxBound] = boxBounds;
    std::vector<double> targetVerticeXPositions(n);
    for (uint32_t i=0; i<n; ++i) {
        targetVerticeXPositions[i] = VkVerticesXPositions[i].second;
    }

    for (uint32_t i=1; i<n; ++i) {
        double alpha = targetVerticeXPositions[i] - targetVerticeXPositions[i-1];
        if (alpha < gapEpsilon) {
            targetVerticeXPositions[i] = targetVerticeXPositions[i-1] + gapEpsilon;
        }
    }

    if (targetVerticeXPositions.back() > rightBoxBound) {
        double beta = targetVerticeXPositions.back() - rightBoxBound;
        for (uint32_t i=0; i<n; ++i) {
            targetVerticeXPositions[i] -= beta;
        }

        // Critical fallback
        if (targetVerticeXPositions.front() < leftBoxBound) {
            double gamma = (rightBoxBound - leftBoxBound) / (n-1);
            for (uint32_t i=0; i<n; ++i) {
                targetVerticeXPositions[i] = leftBoxBound + i*gamma;
            }
        }
    }

    for (uint32_t i=0; i<n; ++i) {
        VkVerticesXPositions[i].second = targetVerticeXPositions[i];
    }
}


void LayoutDrawer::placeLevelAlongXByRank(
    const std::vector<std::pair<uint32_t, double>>& orderedLevel,
    double leftBoxBound, double spacing, double yCoord,
    SparseArray<uint32_t>& orderOnLevel
) {
    const size_t levelSize = orderedLevel.size();
    for (size_t rank = 0; rank < levelSize; ++rank) {
        const uint32_t vIndex = orderedLevel[rank].first;
        orderOnLevel[vIndex] = rank + 1;
        m_layoutPositions[vIndex] = {
            leftBoxBound + static_cast<double>(rank) * spacing,
            yCoord
        };
    }
}


void LayoutDrawer::setLevelYCoord(LevelView& levelVertices, double yCoord) {
    const size_t levelSize = levelVertices.size();
    for (size_t i = 0; i < levelSize; ++i) {
        m_layoutPositions[levelVertices[i]].second = yCoord;
    }
}


double LayoutDrawer::findMaxChildParentXDistanceAtLevel(
    LevelView& levelVertices, int64_t childLevel, bool traceEveryComparison
) const {
    const auto& graph = *m_graph;
    double maxDistance = 0;
    const size_t levelSize = levelVertices.size();
    for (size_t i = 0; i < levelSize; ++i) {
        const uint32_t vIndex = levelVertices[i];
        for (uint32_t uIndex : graph.N(vIndex)) {
            if (graph.getVertex(uIndex).level != childLevel) continue;
            maxDistance = std::max(
                maxDistance, 
                std::abs(m_layoutPositions[vIndex].first - m_layoutPositions[uIndex].first) 
            );
            if (!traceEveryComparison) continue;
            logging::log_trace([&] {
                return
                    "After comparing between " + std::to_string(vIndex) + " and " +
                    std::to_string(uIndex) + ", max distance along x axis bcap is " +
                    std::to_string(maxDistance) + ".";
            });
        }
    }
    return maxDistance;
}


double LayoutDrawer::drawDeepestUncolouredLevel(
    LevelView& levelVertices, size_t lastUncolouredLevel,
    double leftBoxBound, double spacing,
    SparseArray<uint32_t>& orderOnLevel
) {
    const auto& graph = *m_graph;
    double depth = m_algorithmParams.minYDistanceBetweenUncolouredLevels;

    // TODO: fix the get the level for first level colour 
    // (i.e. colour which satisfies parent == null)
    const auto orderedLevel = orderLevelByScore(
        levelVertices,
        [this, &graph](uint32_t uIndex) -> double {
            uint32_t colourSum = 0;
            uint32_t colourCount = 0;
            for (uint32_t vIndex : graph.N(uIndex)) {
                const uint32_t vColour = graph.getVertexColour(vIndex);
                if (vColour != 0 && m_colourNodesPtrs[vColour]->parent->colour == 0) {
                    colourSum += vColour;
                    ++colourCount;
                }
            }
            return (colourCount != 0)
                ? (static_cast<double>(colourSum) / static_cast<double>(colourCount))
                : std::numeric_limits<double>::max();
        }
    );

    placeLevelAlongXByRank(orderedLevel, leftBoxBound, spacing, -depth, orderOnLevel);

    logging::log_debug([&orderedLevel] {
        std::string firstUncolouredLevelOrderStr = "";
        for (const auto& [vIndex, vIndexValue] : orderedLevel) {
            if (firstUncolouredLevelOrderStr.size() != 0) {
                firstUncolouredLevelOrderStr += ", ";
            }
            firstUncolouredLevelOrderStr +=
                std::to_string(vIndex) + "(" + std::to_string(vIndexValue) + ")";
        }
        return "First uncoloured level order: " + firstUncolouredLevelOrderStr + ".";
    });

    logging::log_trace([this] {
        return
            "Checking h for first uncoloured level in graph" +
            std::string(m_optLogGraphId.has_value() ? " with id = " + m_optLogGraphId.value() : "") +
            "...";
    });

    depth = std::max(
        depth, 
        m_algorithmParams.minDistanceBetweenLevelsCoeff * findMaxChildParentXDistanceAtLevel(
            levelVertices, static_cast<int64_t>(lastUncolouredLevel) + 1, true
        )
    );

    logging::log_trace([this, depth] {
        return
            "Checked h for first uncoloured level in graph" +
            std::string(m_optLogGraphId.has_value() ? " with id = " + m_optLogGraphId.value() : "") +
            ", h = " + std::to_string(depth) + ".";
    });

    setLevelYCoord(levelVertices, -depth);
    return depth;
}


double LayoutDrawer::drawUncolouredLevelAbove(
    LevelView& levelVertices, int64_t level, size_t lastUncolouredLevel,
    double leftBoxBound, double spacing, double depthSoFar,
    SparseArray<uint32_t>& orderOnLevel
) {
    const auto& graph = *m_graph;
    const auto orderedLevel = orderLevelByScore(
        levelVertices,
        [&graph, &orderOnLevel, lastUncolouredLevel](uint32_t uIndex) -> double {
            uint32_t rankSum = 0;
            uint32_t childCount = 0;
            for (uint32_t vIndex : graph.N(uIndex)) {
                if (graph.getVertex(vIndex).level > static_cast<int64_t>(lastUncolouredLevel)) {
                    continue;
                }
                rankSum += orderOnLevel.dataAtOrDefault(vIndex);
                ++childCount;
            }
            // Integer division, unlike the deepest level, which divides as doubles.
            // Kept as found: the truncation it causes feeds the ordering.
            return (childCount != 0)
                ? static_cast<double>(rankSum / childCount)
                : std::numeric_limits<double>::max();
        }
    );

    placeLevelAlongXByRank(orderedLevel, leftBoxBound, spacing, 0, orderOnLevel);

    const double depth = depthSoFar + std::max(
        m_algorithmParams.minYDistanceBetweenUncolouredLevels, 
        m_algorithmParams.minDistanceBetweenLevelsCoeff * findMaxChildParentXDistanceAtLevel(
            levelVertices, level + 1, false
        )
    );
    setLevelYCoord(levelVertices, -depth);
    return depth;
}


void LayoutDrawer::drawUncolouredPartOfGraph(
    ArrayOfArraysInterface<uint32_t>& verticesPerLevel, 
    size_t lastUncolouredLevel, 
    const std::pair<double, double>& boxBounds
) {
    const auto [leftBoxBound, rightBoxBound] = boxBounds;
    const double W = rightBoxBound - leftBoxBound;
    SparseArray<uint32_t> uncolouredVerticesOrderOnTheirLevel(m_graph->getVertexCount(), 0);

    auto deepestLevelVertices = verticesPerLevel.getNestedArrayView(lastUncolouredLevel);
    // Every level is spaced for the deepest level's width rather than its own.
    const double spacing = W / (static_cast<double>(deepestLevelVertices.size() + 1));

    double depth = drawDeepestUncolouredLevel(
        deepestLevelVertices, lastUncolouredLevel, leftBoxBound, spacing, 
        uncolouredVerticesOrderOnTheirLevel
    );

    for (int64_t level = static_cast<int64_t>(lastUncolouredLevel) - 1; level >= 0; --level) {
        auto levelVertices = verticesPerLevel.getNestedArrayView(level);
        depth = drawUncolouredLevelAbove(
            levelVertices, level, lastUncolouredLevel, leftBoxBound, spacing, depth, 
            uncolouredVerticesOrderOnTheirLevel
        );
    }
}


void LayoutDrawer::adjustYCoordinatesToUniformLevels() {
    const auto& graph = *m_graph;
    const uint32_t vertexCount = graph.getVertexCount();
    double minX = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    uint32_t maxLevel = 0;

    for (uint32_t index = 0; index < vertexCount; ++index) {
        const auto& vertex = graph.getVertex(index);
        if (!vertex.seeIfLevelComputed()) continue;

        const double x = m_layoutPositions[index].first;
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
        maxLevel = std::max(maxLevel, static_cast<uint32_t>(vertex.level));
    }

    const double layoutWidth = maxX - minX;
    constexpr double targetAspectRatio = 4.0;
    double levelDistance = m_algorithmParams.minRequiredDistanceBetweenAdjacentLevels;
    if (maxLevel > 0) {
        const double distanceForAspectRatio =
            layoutWidth / (targetAspectRatio * static_cast<double>(maxLevel));
        levelDistance = std::max(levelDistance, distanceForAspectRatio);
    }

    for (uint32_t index = 0; index < vertexCount; ++index) {
        const auto& vertex = graph.getVertex(index);
        if (vertex.seeIfLevelComputed()) {
            m_layoutPositions[index].second = static_cast<double>(vertex.level) * levelDistance;
        }
    }
}


}
