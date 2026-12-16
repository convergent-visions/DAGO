#ifndef ALGORITHMS__GRAPH_COLOURER_H
#define ALGORITHMS__GRAPH_COLOURER_H

#include <memory>
#include <optional>
#include <functional>
#include <unordered_map>

#include "../data-structures/Coloured_Graph.h"
#include "../data-structures/Array_of_Arrays.h"
#include "../graph-preprocessing/edge_and_vertex_processing_functions.h"
#include "../utils/traits.h"

namespace algorithms {

using GraphInterface = data_structures::GraphInterface;
using PartiallyDisabledGraph = data_structures::PartiallyDisabledGraph;
using ColouredGraph = data_structures::ColouredGraph;
template <typename T>
using ArrayOfArraysInterface = data_structures::ArrayOfArraysInterface<T>;
template <typename T>
using ArrayOfArrays = data_structures::ArrayOfArrays<T>;
template <typename T>
using NestedArrayView = typename ArrayOfArraysInterface<T>::NestedArrayView;
using Edge = std::pair<uint32_t, uint32_t>;

/// @brief Tells whether `otherColour` is assigned at all and differs from `colour`.
inline bool isDifferentAssignedColour(uint32_t otherColour, uint32_t colour) {
    return otherColour != 0 && otherColour != colour;
}

// TODO: Add skipping non-seperable subgraphs when recursively assigning colours.
// TODO: Add concurrency.
// TODO: Find smarter and more efficient way of reenabling vertices.
class GraphColourer {

public:

    using ColourAcquireFunctionT = std::function<uint32_t(uint32_t)>;

    // Hyperparams which influence the behaviour of the algorithm
    struct AlgorithmParams {

        // Level, cum. disputable edges at level, cum. vertices at level -> bool
        using StartingLevelFunctionT = std::function<bool(uint32_t, uint64_t, uint32_t)>;
        // level, common vertices count -> bool
        using ShouldMergeFunctionT = std::function<bool(uint32_t, uint32_t)>;

        AlgorithmParams(
            StartingLevelFunctionT&& startingLevelFunction, 
            ShouldMergeFunctionT&& shouldMergeFunction, 
            uint32_t minNumberOfVerticesAtStartingLevel
        ) : startingLevelFunction{std::forward<StartingLevelFunctionT>(startingLevelFunction)}, 
            shouldMergeFunction{std::forward<ShouldMergeFunctionT>(shouldMergeFunction)}, 
            minNumberOfVerticesAtStartingLevel{minNumberOfVerticesAtStartingLevel} {}

        // Level, cum. disputable edges, cum. vertices per level -> bool
        StartingLevelFunctionT startingLevelFunction;
        // level, common vertices count -> bool
        ShouldMergeFunctionT shouldMergeFunction;
        uint32_t minNumberOfVerticesAtStartingLevel;

    };

    // Move assignment only allowed for nodes with the same parent to allow sorting with std::sort
    struct ColourHierarchyNode {

        ColourHierarchyNode() : ColourHierarchyNode{0} {}
        ColourHierarchyNode(const ColourHierarchyNode& otherColourHierarchyNode) = delete;
        ColourHierarchyNode(ColourHierarchyNode&& otherColourHierarchyNode) = default;

        explicit ColourHierarchyNode(uint32_t colour) : colour{colour}, parent{nullptr}, depth{0} {}
        ColourHierarchyNode(uint32_t colour, const ColourHierarchyNode* parent) : 
            colour{colour}, parent{parent}, depth{(parent != nullptr) ? (parent->depth)+1 : 0} {}

        ColourHierarchyNode& operator=(const ColourHierarchyNode& otherColourHierarchyNode) = delete;
        ColourHierarchyNode& operator=(ColourHierarchyNode&& otherColourHierarchyNode);    

        void addChild(uint32_t childColour) {
            childrenPtrs.emplace_back(std::make_unique<ColourHierarchyNode>(
                childColour, this
            ));
        }

        uint32_t colour;
        const ColourHierarchyNode* const parent;
        std::vector<std::unique_ptr<ColourHierarchyNode>> childrenPtrs;
        std::vector<uint32_t> verticesOfColour;
        uint32_t depth;
    };

    explicit GraphColourer(const AlgorithmParams& algorithmParams) : 
        m_algorithmParams{algorithmParams}, 
        m_graph{nullptr},
        m_disputableEdgesPerLevel{nullptr},
        m_verticesPerLevel{nullptr}, 
        m_maxCurrentColourIndex{0},
        m_greedyColouringApplyCalls{0},
        m_optLogGraphId{std::nullopt} {}

    void setLogGraphId(const std::string& logGraphId) {m_optLogGraphId = logGraphId;}
    void setLogGraphId(std::string&& logGraphId) {m_optLogGraphId.emplace(std::move(logGraphId));} 

    // Needed: `maxReucursion` >= 1.
    std::pair<ColouredGraph, std::unique_ptr<ColourHierarchyNode>> assignColoursToGraph(
        const GraphInterface& graph, 
        bool recursiveColouring = true, 
        uint32_t maxRecursion = 1,
        bool forceRecomputation = false
    );

private:

    struct ColouringStageMailbox {
        std::vector<uint32_t> receivedOfferPackets;
        int64_t lastPing;

        ColouringStageMailbox() : receivedOfferPackets{}, lastPing{-1} {}

        void resetForPing(int64_t ping) {
            if (lastPing == ping) return;
            receivedOfferPackets.clear();
            receivedOfferPackets.shrink_to_fit(); // TODO: decide if this line should remain
            lastPing = ping;
        }
    };

    /// @brief The buffers the greedy colouring reuses from one level to the next.
    /// @details Held together rather than passed one by one, and reused rather than
    ///          rebuilt, so that a level costs no allocation of its own.
    struct GreedyColouringBuffers {
        /// One mailbox per vertex of the graph, carrying the offers it received.
        std::vector<ColouringStageMailbox> vertexMailboxes;
        /// The vertices of the level being processed, plus any pulled in by rerouting.
        std::vector<uint32_t> levelVertices;
        /// The vertices below the level that received at least one offer.
        std::vector<uint32_t> offeredVertices;
        /// The vertices below a merged set whose colour the recolouring may move.
        std::vector<uint32_t> verticesBelowSet;
        /// The distinct colours held inside one merged set.
        std::unordered_set<uint32_t> candidateColours;
        /// @warning Shared by the colour assignment and the merge step on purpose.
        ///          Clearing a map does not shrink its bucket count, so a map that has
        ///          held one phase's keys iterates its next fill in a different order,
        ///          and both phases pick a winner by scanning for a maximum. Splitting
        ///          this in two therefore changes which key wins a tie, and with it the
        ///          colouring.
        std::unordered_map<uint32_t, uint64_t> offerCounts;
        /// One shared set per vertex; vertices merged together share one set object.
        std::vector<std::shared_ptr<std::unordered_set<uint32_t>>> mergeSetsPointers;
    };

    /// @brief Collects a level and offers its colours to the vertices below it.
    static void collectLevelAndSendOffers(
        GraphInterface& graph, ArrayOfArraysInterface<uint32_t>& verticesPerLevel, size_t k,
        uint32_t minColour, uint32_t maxColour,
        const std::optional<int64_t>& optNativeColour,
        GreedyColouringBuffers& buffers, const std::vector<uint32_t>& vertexColours
    );

    /// @brief Gives each offered vertex the colour it was offered most often.
    void assignColoursByMajorityOffer(
        GreedyColouringBuffers& buffers, std::vector<uint32_t>& vertexColours, bool traceVvEnabled
    ) const;

    /// @brief Unions the level's vertices into merge sets by how often they offered each other.
    static void buildMergeSets(
        const AlgorithmParams& algorithmParams, size_t k, GreedyColouringBuffers& buffers
    );

    /// @brief Gives each merged set holding more than one colour the colour that scores best.
    void recolourMergedSets(
        GraphInterface& graph, size_t k, GreedyColouringBuffers& buffers,
        std::vector<uint32_t>& vertexColours, bool traceEnabled
    ) const;

    // Returns `{false, _}` if no valid starting level was found, otherwise returns `{true, starting_level}`.
    /// @brief Finds the first level eligible for greedy colouring.
    static std::pair<bool, uint32_t> determineTheStartingLevel(
        const AlgorithmParams& algorithmParams, 
        const ArrayOfArraysInterface<uint32_t>& verticesPerLevel,
        const ArrayOfArraysInterface<Edge>& disputableEdgesPerLevel
    );
    
    // Disables all vertices on levels `1`, `2`, ..., `l-1`.
    static PartiallyDisabledGraph createPartiallyDisabledGraphCutOffAtL(
        GraphInterface& graph, const ArrayOfArraysInterface<uint32_t>& verticesPerLevel, uint32_t cutOffLevel
    );

    /// @brief Gives every vertex of the starting level a fresh colour of its own.
    /// @return The first and the last colour handed out, inclusive.
    static std::pair<uint32_t, uint32_t> seedStartingLevelColours(
        NestedArrayView<uint32_t>& startingLevelVertices,
        ColourAcquireFunctionT& colourAcquirerFunction,
        std::vector<uint32_t>& vertexColours
    );

    /// @brief Pulls vertices whose colour fell outside the native range back into it.
    /// @details Each such vertex takes the colour most common among its neighbours,
    ///          falling back to the lowest colour of the range when it has none.
    /// @warning Two defects are preserved here rather than repaired.
    ///          First, the reverse neighbourhood is never read: both passes call N,
    ///          so forward neighbours are counted twice and no parent is consulted.
    ///          Second, the guard meant to ignore colours outside the range reads
    ///          `colour < minC && colour > maxC`, which no colour satisfies, so every
    ///          neighbouring colour is counted including those outside the range.
    ///          Neither currently shows: a probe over the four test graphs found the
    ///          body entered on no vertex at all, every colour already being inside
    ///          the range. Repairing them changes nothing measurable today, but both
    ///          would matter the moment a vertex does fall outside.
    static void repairColoursOutsideRange(
        GraphInterface& graph,
        ArrayOfArraysInterface<uint32_t>& verticesPerLevel,
        uint32_t startingLevel, uint32_t minColour, uint32_t maxColour,
        std::vector<uint32_t>& vertexColours
    );

    // Returs min colour and max colour respectively introduced in the call.
    // This one is not static only because we don't want to reinitialize merge sets every time.
    std::pair<uint32_t, uint32_t> applyGreedyColouring(
        GraphInterface& graph, 
        const AlgorithmParams& algorithmParams, 
        ArrayOfArraysInterface<uint32_t>& verticesPerLevel, 
        // ArrayOfArraysInterface<Edge>& disputableEdgesPerLevel,
        uint32_t startingLevel, 
        std::vector<uint32_t>& vertexColours,
        ColourAcquireFunctionT&& colourAcquirerFunction, 
        std::optional<int64_t> optNativeColour = std::nullopt
    );

    /// @brief Renders the vertices of every non empty level, for the debug log.
    /// @param graphForNewColoursPtr When given, each vertex is followed by its colour
    ///        in that graph; when null, only the indices are listed.
    static std::string describeVerticesPerLevel(
        ArrayOfArraysInterface<uint32_t>& verticesPerLevel,
        const ColouredGraph* graphForNewColoursPtr
    );

    /// @brief Copies the colour vector into the graph for every vertex still in the container.
    static void writeColoursIntoGraph(
        ColouredGraph& graph,
        ArrayOfArraysInterface<uint32_t>& verticesPerLevel,
        const std::vector<uint32_t>& vertexColours
    );

    /// @brief Narrows the vertex and disputable edge containers down to one colour.
    /// @details Highlighting is on only while the two containers are built, and is off
    ///          again by the time the result is returned.
    static std::pair<ArrayOfArrays<uint32_t>, ArrayOfArrays<Edge>> findContainersForColour(
        ColouredGraph& graph, uint32_t colour,
        ArrayOfArraysInterface<uint32_t>& verticesPerLevel,
        ArrayOfArraysInterface<Edge>& disputableEdgesPerLevel
    );

    // This one calls applyInitialGreedyColouring so it cannot be static either. 
    void buildColourHierarchyRecursivelyRootedAtColour(
        ColouredGraph& graph,
        const AlgorithmParams& algorithmParams, 
        ArrayOfArraysInterface<uint32_t>& verticesPerLevel, 
        ArrayOfArraysInterface<Edge>& disputableEdgesPerLevel,
        ColourHierarchyNode& colourHierarchyRoot, 
        std::vector<uint32_t>& vertexColours,
        uint32_t leftRecursionLevels, 
        ColourAcquireFunctionT&& colourAcquireFunction
    );

    static void instantlyRerouteOfferPacketsToPreds(
        GraphInterface& graph, uint32_t minValidColour, uint32_t maxValidColour,
        uint32_t vIndex, uint32_t offeringVertexIndex, size_t k, 
        std::vector<ColouringStageMailbox>& vertexMailboxes, 
        const std::vector<uint32_t>& vertexColours, 
        std::vector<uint32_t>& Vkr
    );

    template <typename T>
    static std::enable_if_t<utils::is_iterable_and_stores_int_type_v<T>, uint64_t> 
    calculateSimpleScoreForColouring(
        GraphInterface& graph, const T* vertexSubsetPtr, const std::vector<uint32_t>& vertexColours
    ) {
        if (vertexSubsetPtr == nullptr) return 0;

        uint64_t interColourEdgesCount = 0;
        const auto& vertexSubset = *vertexSubsetPtr;
        for (const auto uIndex : vertexSubset) {
            const uint32_t uColour = vertexColours[uIndex];
            for (const auto vIndex : graph.N(uIndex)) {
                if (isDifferentAssignedColour(vertexColours[vIndex], uColour)) {
                    ++interColourEdgesCount;
                }
            }
            for (const auto vIndex : graph.NR(uIndex)) {
                if (isDifferentAssignedColour(vertexColours[vIndex], uColour)) {
                    ++interColourEdgesCount;
                }
            }
        }
        return interColourEdgesCount;
    }

    template <typename T>
    static std::enable_if_t<utils::is_iterable_and_stores_int_type_v<T>, void>
    applyBestColouring(
        GraphInterface& graph, uint32_t c, const T& vertexSubset, std::vector<uint32_t>& vertexColours
    ) {
    
        for (const auto uIndex : vertexSubset) {
            const uint32_t ownColour = vertexColours[uIndex];
            if (ownColour == c) continue;
            uint32_t ownColourCount = 0;
            uint32_t cCount = 0;
            for (const auto vIndex : graph.NR(uIndex)) {
                const uint32_t vColour = vertexColours[vIndex];
                if (vColour == ownColour) ++ownColourCount;
                else if (vColour == c) ++cCount;
            }

            // TODO: Consider if should include this
            for (const auto wIndex : graph.N(uIndex)) {
                const uint32_t wColour = vertexColours[wIndex];
                if (wColour == ownColour) ++ownColourCount;
                else if (wColour == c) ++cCount;
            }

            if (cCount >= ownColourCount) vertexColours[uIndex] = c;
        }
    }

    static void fillColourHierarchyNodesVector(
        ColourHierarchyNode& colourNode, 
        std::vector<ColourHierarchyNode*>& colourHierarchyNodes
    );

    /// @brief Computes the disputable edges per level unless they are already available.
    void computeDisputableEdgesPerLevel(bool forceRecomputation) {
        if (!forceRecomputation && m_disputableEdgesPerLevel != nullptr) return;
        m_disputableEdgesPerLevel = std::make_unique<ArrayOfArrays<Edge>>(
            graph_preprocessing::findDisputableEdgesPerLevel(*m_graph)
        );
        // auto& disputableEdgesPerLevelValue = *(m_disputableEdgesPerLevel.value());
        // size_t n = disputableEdgesPerLevelValue.getNumberOfNestedArrays();
        // m_cumDisputableEdgesPerLevelCounts = std::vector<size_t>(n, 0);
        // auto& cumDisputableEdgesPerLevelCountsValue = m_cumDisputableEdgesPerLevelCounts.value();
        // cumDisputableEdgesPerLevelCountsValue[0] = disputableEdgesPerLevelValue.getSizeOfArr(0);
        // for (size_t level=1; level<n; ++level) {
        //     cumDisputableEdgesPerLevelCountsValue[level] = cumDisputableEdgesPerLevelCountsValue[level-1] + disputableEdgesPerLevelValue.getSizeOfArr(level);
        // }
    }

    /// @brief Computes the vertices per level unless they are already available.
    void computeVerticesPerLevel(bool forceRecomputation) {
        if (!forceRecomputation && m_verticesPerLevel != nullptr) return;
        m_verticesPerLevel = std::make_unique<ArrayOfArrays<uint32_t>>(
            graph_preprocessing::findVerticesPerLevels(*m_graph)
        );
        // TODO: extract to seperate function
        // auto& verticesPerLevelValue = *(m_verticesPerLevel.value());
        // size_t n = m_verticesPerLevel.value()->getNumberOfNestedArrays();
        // m_cumVerticesPerLevelCounts = std::vector<size_t>(n, 0);
        // auto& cumVerticesPerLevelCountsValue = m_cumVerticesPerLevelCounts.value();
        // cumVerticesPerLevelCountsValue[0] = verticesPerLevelValue.getSizeOfArr(0);
        // for (size_t level=1; level<n; ++level) {
        //     cumVerticesPerLevelCountsValue[level] = cumVerticesPerLevelCountsValue[level-1] + verticesPerLevelValue.getSizeOfArr(level);
        // }
    }

    const AlgorithmParams m_algorithmParams;

    const GraphInterface* m_graph;
    std::unique_ptr<ArrayOfArraysInterface<Edge>> m_disputableEdgesPerLevel;
    std::unique_ptr<ArrayOfArraysInterface<uint32_t>> m_verticesPerLevel; 

    uint32_t m_maxCurrentColourIndex;
    uint32_t m_greedyColouringApplyCalls;

    std::optional<std::string> m_optLogGraphId;

};

}

#endif