#ifndef ALGORITHMS__LAYOUT_DRAWER_H
#define ALGORITHMS__LAYOUT_DRAWER_H

#include <tuple>
#include <vector>
#include <functional>
#include <optional>
#include <type_traits>
#include <array>

#include "../data-structures/Coloured_Graph.h"
#include "Graph_Colourer.h"
#include "../data-structures/Sparse_Matrix.h"
#include "../data-structures/Bucketified_Line_Segment.hpp"
#include "../data-structures/One_Pair_Field_Array_Wrapper.hpp"
#include "../graph-preprocessing/edge_and_vertex_processing_functions.h"
#include "../utils/arithmetic_ops_for_pair_overloads.hpp"
#include "../logging/boost_logging.hpp"

namespace algorithms {

using CartesianCoords = std::pair<double, double>;
using ColouredGraph = data_structures::ColouredGraph;
using ColourHierarchyNode = GraphColourer::ColourHierarchyNode;
template <typename T, bool Symmetrical>
using SparseMatrix = data_structures::SparseMatrix<T, Symmetrical, true>;
template <typename T>
using SparseArray = data_structures::SparseArray<T, true>;
template <typename T>
using ArrayOfArraysInterface = data_structures::ArrayOfArraysInterface<T>;
using Vertex = data_structures::GraphInterface::Vertex;
using LevelView = data_structures::ArrayOfArraysInterface<uint32_t>::NestedArrayView;
template <typename T, typename LC, typename I>
using BucketifiedLineSegment = data_structures::BucketifiedLineSegment<T, LC, I>;
template <typename T, typename R, typename S, size_t PairIndex>
using OnePairFieldArrayWrapper = data_structures::OnePairFieldArrayWrapper<T, R, S, PairIndex>; 

// TODO: Adapt the class to work with recursive colours
class LayoutDrawer {

public:

    struct AlgorithmParams {

        // u_colour, u_level, v_colour, v_level -> F_interspring(u, v) that affects u
        using FInterspringCalculatorT = std::function<std::pair<double, double>(uint32_t, uint32_t, uint32_t, uint32_t)>;
        // f_interspring_from_child -> f_interspring to add to vertex
        using FInterspringPushUpwardsValueCalculatorT = std::function<std::pair<double, double>(std::pair<double, double>)>;
        // max_vertex_count_on_a_single_level -> epsilon
        using EpsilonForColourRootCalculatorT = std::function<double(uint32_t)>;
        // epsilon -> max_vertex_count_on_a_single_level
        using MaxVertexCountFromEpsilonCalculatorT = std::function<uint32_t(double)>;
        // number_of_vertices_in_F_collection, interval_width -> max noise epsilon 
        using MaxNoiseEpsilonCalculatorT = std::function<double(uint32_t, double)>;

        FInterspringCalculatorT FInterspringCalculator;
        FInterspringPushUpwardsValueCalculatorT FInterspringPushUpwardsValueCalculator;
        EpsilonForColourRootCalculatorT epsilonForColourRootCalculator;
        MaxVertexCountFromEpsilonCalculatorT maxVertexCountFromEpsilonCalculator;
        MaxNoiseEpsilonCalculatorT maxNoiseEpsilonCalculator;
        std::function<double()> randomDeltaNoiseCoeffCalculator;
        std::function<uint32_t(uint32_t)> numberOfBucketsCalculator;

        double firstLevelChildPadding;
        double nestedColourChildPadding;
        double gAcceleration;
        double baseVerexWeight;
        double addWeightFromChildrenCoeff;
        double kInitialLayoutCoeff;
        double nextLevelDownCoeffForPredicted;
        double minDistanceBetweenLevelsCoeff;

        // Expressed in degrees (0, 2PI)
        float minRequiredEdgeAngleRequriedRad;
        double minRequiredDistanceBetweenAdjacentLevels;
        
        double sCoeff;
        double defaultAlphaP;
        double defaultBetaP;
        double marginPadding;
        double pullUpCoeff;


        double minBoxWidthForUncoloured;
        double minYDistanceBetweenUncolouredLevels;
    }; 

    LayoutDrawer(const AlgorithmParams& algorithmParams) : 
        m_algorithmParams{algorithmParams},
        m_graph{nullptr}, m_rootColourNode{nullptr}, 
        m_cumFInterspring{1}, m_epsilonsForVertices{0},
        m_layoutXPositionsWrapperPtr{nullptr},
        m_optLogGraphId{std::nullopt} {}

    LayoutDrawer(AlgorithmParams&& algorithmParams) : 
        m_algorithmParams{std::move(algorithmParams)},
        m_graph{nullptr}, m_rootColourNode{nullptr}, 
        m_cumFInterspring{1}, m_epsilonsForVertices{0},
        m_layoutXPositionsWrapperPtr{nullptr},
        m_optLogGraphId{std::nullopt} {}

    std::vector<CartesianCoords> findLayoutForGraph(
        ColouredGraph& graph, ColourHierarchyNode& rootColourNode,
        double defaultEpsilon  
    );

    void setLogGraphId(const std::string& logGraphId) {m_optLogGraphId = logGraphId;}
    void setLogGraphId(std::string&& logGraphId) {m_optLogGraphId.emplace(std::move(logGraphId));}

private:

    using EqualColourDepthColourFinderT = std::function<std::pair<uint32_t, uint32_t>(uint32_t, uint32_t)>;

    struct F {
        
        using PotentialMinimaListT = std::variant<const std::array<double, 1>, const std::array<double, 3>>;

        F(const Vertex& v, const double& xp) : v{v}, xp{xp} {} 
        virtual double operator()(double x, uint32_t k) const = 0;
        virtual PotentialMinimaListT getPotentialMinima() const = 0;

        const Vertex& v;
        const double& xp;

        virtual ~F() = default;
    };

    struct Fp : public F {

        Fp(const Vertex& v, const double& xp, double alphaP, double betaP, double gP) :
            F{v, xp}, alphaP{alphaP}, betaP{betaP}, gP{gP} {}

        double operator()(double x, uint32_t k) const override {
            if (x - (xp + gP) >= 0) {
                return alphaP * (x - xp - gP);
            } else if (xp + gP >= x && x >= xp) {
                return betaP * (-x + xp + gP);
            } else {
                return operator()(2*xp - x, k);
            }
        }

        PotentialMinimaListT getPotentialMinima() const override {
            return std::array<double, 3>{xp, xp + gP, xp - gP};
        }

        double alphaP;
        double betaP;
        double gP;
    };

    struct Fcs : public F {

        Fcs(const Vertex& v, const double& xp, double alphaP) :
            F{v, xp}, alphaP{alphaP} {}

        double operator()(double x, uint32_t k) const override {
            if (k != v.level) {
                throw std::runtime_error{
                    "Fcs error: attempted to call the function with a disallowed k value ("
                    + std::string("k must be equal to " + v.level) + ")"
                }; 
            }
            if (x - xp >= 0) {
                return alphaP * (x - xp);
            } else {
                return operator()(2*xp - x, k);
            }
        }

        PotentialMinimaListT getPotentialMinima() const override {
            return std::array<double, 1>{xp};
        }

        double alphaP;    

    };

    struct FCollection : public std::vector<std::unique_ptr<F>> {

        using BaseClass = std::vector<std::unique_ptr<F>>;

        // Note: Does not check if the real underlying value is of type Fp
        void emplace_back_fp(std::unique_ptr<F>&& uniqueFPtrRValue, uint32_t vIndex) {
            BaseClass::emplace_back(std::move(uniqueFPtrRValue));
            ++FpCount;    
            FpVertexIndices.emplace_back(vIndex);
        }

        // Note: Does not check if the real underlying value is of type Fcs
        void emplace_back_fcs(std::unique_ptr<F>&& uniqueFPtrRValue, uint32_t vIndex) {
            BaseClass::emplace_back(std::move(uniqueFPtrRValue));
            ++FcsCount;
        }

        std::vector<uint32_t> getFpVertexIndices() const {return FpVertexIndices;}
        std::vector<uint32_t> extractFpVertexIndices() {return std::move(FpVertexIndices);}

        uint32_t FpCount;
        uint32_t FcsCount;
        std::vector<uint32_t> FpVertexIndices;
        std::vector<uint32_t> FcsVertexIndices;
    };

    void performPinkIndicesConstruction(
        uint32_t& currentPink, 
        std::optional<std::reference_wrapper<std::string>> optPinkIndicesStrRef = std::nullopt, 
        std::optional<std::reference_wrapper<ColourHierarchyNode>> optColourNode = std::nullopt
    );

    void performBlueIndicesConstruction(
        uint32_t& currentBlue,
        std::optional<std::reference_wrapper<std::string>> optBlueIndicesStrRef = std::nullopt, 
        std::optional<std::reference_wrapper<ColourHierarchyNode>> optColopurNode = std::nullopt
    );

    void emplaceColourNodesInArray();

    void buildfirstVertexOfColourForLevelMarkers();

    void performEmplacingColourNodesInArrayForColourSubtree(
        std::optional<std::reference_wrapper<ColourHierarchyNode>> optColourNode = std::nullopt
    );

    void buildBaseCumFInterspring(EqualColourDepthColourFinderT&& equalColourDepthColourFinder);

    // Only call this after base cumFInterspring has been built.
    void transferFInterspringUpwards(const ArrayOfArraysInterface<uint32_t>& verticesPerLevel);

    uint32_t findMaxWidthForColourSubgraphNotNested(uint32_t colourRootIndex);

    void findEpsilonsForColourRoots(
        // SparseArray<double>& epsilonsForVertices, 
        std::optional<std::reference_wrapper<ColourHierarchyNode>> optColourNode = std::nullopt
    );

    // Returns fixed right box bound, which may become larger than `boxBounds.second`
    // because of nested level padding between child colour boxes, 
    // see (`m_algorithmParams.nestedColourChildPadding`).
    double findLayoutForColouredSubgraph(
        const ArrayOfArraysInterface<uint32_t>& verticesPerLevelForColour, 
        const std::pair<double, double>& startingPositionForColourRoot, 
        const std::pair<double, double>& boxBounds
    );

    /// @brief Orders colours by leaf status and the first level of their children.
    std::vector<uint32_t> findNestedColourOrder() const;

    void drawNestedColourSubgraphs(
        const std::vector<uint32_t>& colourOrder
    );

    void fixUpwardPointingEdgesInColourNodeChildren(const ColourHierarchyNode& colourNode);

    void adjustAllYCoordinatesToSatisifyDownwardFlow();

    /// @brief Writes each vertex of the ordering along X, spaced evenly from the left bound.
    /// @details The rank a vertex gets, counted from one, is recorded in orderOnLevel.
    void placeLevelAlongXByRank(
        const std::vector<std::pair<uint32_t, double>>& orderedLevel,
        double leftBoxBound, double spacing, double yCoord,
        SparseArray<uint32_t>& orderOnLevel
    );

    /// @brief Gives every vertex of the level the same Y coordinate.
    void setLevelYCoord(LevelView& levelVertices, double yCoord);

    /// @brief Returns the widest X gap between a vertex and a child sitting on childLevel.
    double findMaxChildParentXDistanceAtLevel(
        LevelView& levelVertices, int64_t childLevel, bool traceEveryComparison
    ) const;

    /// @brief Numbers the colours for the interspring test, logging the result when asked.
    void constructPinkAndBlueIndices();

    /// @brief Indexes the colour nodes, orders each colour's vertices by level and marks levels.
    void prepareColourNodesArray();

    /// @brief Builds the per vertex interspring force and carries it up the levels.
    void buildCumulativeInterspringForces(
        const ArrayOfArraysInterface<uint32_t>& verticesPerLevel
    );

    /// @brief Sizes the position vector, its X view and the per vertex Fp record.
    void initialiseLayoutPositions(size_t vertexCount);

    /// @brief Lays out each first level colour side by side.
    /// @return The right hand bound the colours ended up occupying.
    double drawFirstLevelColourSubgraphs(ColourHierarchyNode& rootColourNode);

    /// @brief Returns the box width to give the uncoloured part.
    double findRightBoxBoundForUncoloured(
        ArrayOfArraysInterface<uint32_t>& verticesPerLevel,
        double leftBound, double rightBoundFromColours
    ) const;

    /// @brief Returns the last level before the first one holding a coloured vertex.
    size_t findLastLevelWithNoColoured(ArrayOfArraysInterface<uint32_t>& verticesPerLevel) const;

    /// @brief Lays the subgraph of one colour out and records its largest Y coordinate.
    /// @details The result is stored in m_colourSubgraphsLargestYCoords, keyed by colour.
    void findInitialLayoutForColouredSubgraph(
        ArrayOfArraysInterface<uint32_t>& verticesPerLevelForColour, 
        std::pair<double, double> startingPositionForColourRoot, 
        const std::pair<double, double>& boxBounds
    );

    /// @brief Guesses a Y coordinate per level, used where a vertex has no parent of its colour.
    std::vector<double> predictYCoordsPerLevel(
        size_t levelCount, double startingY, double widthDivSqrt2
    ) const;

    /// @brief Orders a level so that the vertices with the most same-colour parents come first.
    void sortLevelByColourBackEdgeCount(LevelView& levelVertices, uint32_t colour) const;

    /// @brief Tells whether the vertex keeps the X position of its first Fcs instead of a new one.
    /// @details True only when every Fcs vertex sits on the same level and carries the same Fp
    ///          set as this vertex. A malformed Fcs is logged and read as false.
    bool shouldSkipNoiseForVertex(
        uint32_t vIndex, uint32_t vLevel, uint32_t colour, const FCollection& FCollectionV
    ) const;

    /// @brief Finds the X position for one vertex from its F collection.
    double findXPositionForVertex(
        uint32_t vIndex, uint32_t vLevel, const FCollection& FCollectionV,
        bool skipAddingNoise, const std::pair<double, double>& boxBounds, double boxWidth
    ) const;

    /// @brief Pushes a level's vertices into the box and opens gaps between them.
    void spreadLevelAlongXAxis(
        LevelView& levelVertices, const std::pair<double, double>& boxBounds,
        double boxWidth, uint32_t colour, size_t level
    );

    /// @brief Returns the widest X gap between a vertex of the level and a parent of its colour.
    /// @warning The running maximum is only updated when the colour is 3, which looks like a
    ///          debugging guard left behind. For every other colour the result stays zero and
    ///          the Y spacing below falls back to its second term. Removing the guard moves
    ///          the layout, so it stays until that is decided deliberately.
    double findMaxParentChildXDistanceInLevel(
        const LevelView& levelVertices, uint32_t colour, size_t level
    ) const;

    /// @brief Places a level vertically below the lowest parent of each vertex's colour.
    /// @warning For a vertex with no parent of its colour this reads predictedYCoords[level - 1].
    ///          `level` is zero whenever the colour's lowest level holds more than one vertex,
    ///          because an artificial root is added there without advancing the level counter,
    ///          and that root is given colour 0 rather than this colour. The index then wraps
    ///          and the read lands before the vector: measured 47 times over four test graphs,
    ///          returning a denormal near 1e-322 where the colour root's Y was wanted. Repairing
    ///          it moves the layout, so it is left as it is and reported instead.
    void assignYCoordsForLevel(
        const LevelView& levelVertices, uint32_t colour, size_t level,
        const std::vector<double>& predictedYCoords, double maxParentChildXDistance,
        double& largestYCoord
    );

    void moveVerticeFromXOptBasedOnNoise(
        double xOpt, double noise, 
        BucketifiedLineSegment<
            uint32_t, OnePairFieldArrayWrapper<double, double, double, 1>&, size_t
        >& xPositionsBucketified
    );

    // `otherBorderInfSign` can be either 1 (for +inf) or -1 (for -inf)
    void moveAllVerticesInXRangeToNewXRange(
        const std::pair<double, double>& baseXRange, double newXRangeBorder, 
        int8_t otherBorderInfSign, double moveDistanceFunctionSubtrahend, double moveDistanceFunctionCoeff, 
        BucketifiedLineSegment<
            uint32_t, OnePairFieldArrayWrapper<double, double, double, 1>&, size_t
        >& xPositionsBucketified, 
        std::optional<std::reference_wrapper<std::vector<uint32_t>>> precomputedVerticesInXRangeIndices = std::nullopt
    );

    FCollection buildFCollectionForVertex(
        uint32_t vIndex, const std::unordered_set<uint32_t>& alreadyDrawnVerticesSet, double wPrim
    );

    std::unique_ptr<F> buildF(
        uint32_t vIndex, uint32_t k, double s
        // double alphaP, double betaP
    ) const;

    double findPositionXThatMinimizesFCollection(
        const std::vector<std::unique_ptr<F>>& FCollection, uint32_t k
    ) const;

    void moveElementsToTheInterval(
        const std::pair<double, double>& intervalBounds, 
        std::vector<std::pair<uint32_t, double>>& VkVerticesXPositions 
    ) const;

    void createGapsAlongXAxisBetweenVertices(
        std::vector<std::pair<uint32_t, double>>& VkVerticesXPositions,
        const std::pair<double, double>& boxBounds, double gapEpsilon
    );

    // void createGapForTwoConsecutiveVertices(
    //     std::vector<std::pair<uint32_t, double>>& VkVerticesXPositions, 
    //     size_t i, std::optional<double>& gamma, 
    //     const std::pair<double, double>& boxBounds, double gapEpsilon
    // );

    // TODO: Come up with a better way of drawing uncoloured vertices
    /// @brief Draws the levels at and above the last one holding no coloured vertex.
    /// @param lastUncolouredLevel The deepest level drawn; the walk goes upwards from there.
    void drawUncolouredPartOfGraph(
        ArrayOfArraysInterface<uint32_t>& verticesPerLevel, 
        size_t lastUncolouredLevel, 
        const std::pair<double, double>& boxBounds
    );

    /// @brief Draws the deepest uncoloured level, ordered by the colours its vertices point into.
    /// @return The Y offset, as a positive depth, that the level settled at.
    double drawDeepestUncolouredLevel(
        LevelView& levelVertices, size_t lastUncolouredLevel,
        double leftBoxBound, double spacing,
        SparseArray<uint32_t>& orderOnLevel
    );

    /// @brief Draws one level above the deepest, ordered by where its children landed.
    /// @return The Y offset for the level, the given depth plus this level's own step.
    double drawUncolouredLevelAbove(
        LevelView& levelVertices, int64_t level, size_t lastUncolouredLevel,
        double leftBoxBound, double spacing, double depthSoFar,
        SparseArray<uint32_t>& orderOnLevel
    );

    const AlgorithmParams m_algorithmParams;

    ColouredGraph* m_graph;
    ColourHierarchyNode* m_rootColourNode;
    std::vector<ColourHierarchyNode*> m_colourNodesPtrs;
    std::vector<bool> m_colourSubgraphAlreadyDrawn;
    std::vector<std::pair<double, double>> m_colourSubgraphsXBoxBounds;
    std::vector<double> m_colourSubgraphsLargestYCoords;
    uint32_t m_maxColour;

    // rows - colours, columns - levels
    SparseMatrix<uint32_t, false> m_firstVertexOfColourForLevelMarkers;
    std::vector<double> m_maxYCoordForALevel;
    std::vector<long double> m_cumYCoordDiffForLevels;
    std::vector<uint32_t> m_termCountForLevels;

    std::vector<uint32_t> m_pinkIndices;
    std::vector<uint32_t> m_blueIndices;
    SparseArray<std::pair<double, double>> m_cumFInterspring;
    SparseArray<double> m_epsilonsForVertices;

    std::vector<std::pair<double, double>> m_layoutPositions;
    std::unique_ptr<OnePairFieldArrayWrapper<double, double, double, static_cast<uint8_t>(1)>> m_layoutXPositionsWrapperPtr;
    std::vector<std::pair<int64_t, std::vector<uint32_t>>> m_lastFpIndices;

    std::optional<std::string> m_optLogGraphId;

    /// @brief Sets a common Y coordinate for each assigned graph level.
    void adjustYCoordinatesToUniformLevels();

};

}

#endif