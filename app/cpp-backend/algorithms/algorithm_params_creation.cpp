#include "algorithm_params_creation.hpp"

#include <cmath>
#include <random>

#include "../utils/signum.hpp"

namespace algorithms {

GraphColourer::AlgorithmParams createGraphColourerAlgParams(
    const GraphColourerTuningParams& params
) {
    return GraphColourer::AlgorithmParams(
        [
            dEdgesThresholdCoeff = params.dEdgesThresholdCoeff,
            minCumCountOfVertices = params.minCumCountOfVertices
        ](
            uint32_t level,
            uint64_t cumDisputableEdgesAtLevel,
            uint32_t cumVerticesAtLevel
        ) -> bool {
            if (cumVerticesAtLevel < minCumCountOfVertices) {
                return false;
            }

            return level >= 1 &&
                (cumDisputableEdgesAtLevel * dEdgesThresholdCoeff)
                    > cumVerticesAtLevel;
        },

        [
            mergeCommonVerticesThreshold =
                params.mergeCommonVerticesThreshold
        ](
            uint32_t level,
            uint32_t commonVerticesCount
        ) -> bool {
            return commonVerticesCount >= mergeCommonVerticesThreshold;
        },

        params.minNumberOfVerticesAtStartingLevel
    );
}

GraphColourer::AlgorithmParams createDefaultGraphColourerAlgParams() {
    return createGraphColourerAlgParams(
        GraphColourerTuningParams{}
    );
}


LayoutDrawer::AlgorithmParams createLayoutDrawerAlgParams(
    const LayoutDrawerTuningParams& params
) {
    LayoutDrawer::AlgorithmParams layoutAlgorithmParams;
    
    layoutAlgorithmParams.FInterspringCalculator = [
        w1XInterspring = params.xInterspringWeight,
        w2XInterspring = params.xInterspringPower,
        w1YInterspring = 3.0,
        w2YInterspring = 1.0,
        w3YInterspring = 1.0,
        w4YInterspring = 1.0
    ](
        uint32_t uColour, 
        uint32_t uLevel, 
        uint32_t vColour, 
        uint32_t vLevel) -> std::pair<double, double> {
        int64_t a = static_cast<int64_t>(uColour) - static_cast<int64_t>(vColour);
        uint32_t b = std::abs(a);
        int64_t c = static_cast<int64_t>(uLevel) - static_cast<int64_t>(vLevel);
        
        return {
            w1XInterspring
                * static_cast<double>(std::pow(b, w2XInterspring))
                * utils::signum(static_cast<double>(-a)),

            w1YInterspring
                * static_cast<double>(std::pow(b, w2YInterspring))
                * w3YInterspring
                * static_cast<double>(
                    std::pow(std::abs(c), w4YInterspring)
                )
                * utils::signum(static_cast<double>(c))
        };
    };
    
     layoutAlgorithmParams.FInterspringPushUpwardsValueCalculator =
        [
            coeff = params.interspringUpwardsTransferCoeff
        ](auto p) -> std::pair<double, double> {
            return {
                p.first * coeff,
                0
            };
        };

    layoutAlgorithmParams.epsilonForColourRootCalculator = [
        boxWidthCoeff = params.boxWidthCoeff
    ](uint32_t maxWidth) -> double {
        return static_cast<double>(maxWidth) * boxWidthCoeff;
    };

    layoutAlgorithmParams.maxVertexCountFromEpsilonCalculator = [inverseBoxWidthCoeff = 1.0 / params.boxWidthCoeff](double epsilon) -> 
    uint32_t {
        return static_cast<uint32_t>(epsilon * inverseBoxWidthCoeff);
    };

    layoutAlgorithmParams.maxNoiseEpsilonCalculator = [intervalWidthPercentage = params.noiseIntervalWidthPercentage]
    (uint32_t n, double intervalWidth) -> double {
        double eps0 = intervalWidth * intervalWidthPercentage;
        return eps0 / std::log2(static_cast<double>(n+1));
    };

    layoutAlgorithmParams.randomDeltaNoiseCoeffCalculator = [low=0.2, high=0.4]() -> double {
        // Per thread, not per process: requests are served on their own threads and a
        // shared mt19937 would be written by several of them at once.
        thread_local std::random_device rd;
        thread_local std::mt19937 rng(rd());
        thread_local std::uniform_real_distribution<double> dist(low, high);
        return dist(rng);
    };

    layoutAlgorithmParams.numberOfBucketsCalculator = [targetNumOfElementsPerBucket = 12.0](uint32_t cumNumberOfElements) -> uint32_t {
        return static_cast<uint32_t>(
            std::ceil(static_cast<double>(cumNumberOfElements) / targetNumOfElementsPerBucket)
        );
    };

    layoutAlgorithmParams.firstLevelChildPadding = 2.5;
    layoutAlgorithmParams.nestedColourChildPadding = params.nestedColourChildPadding;
    layoutAlgorithmParams.gAcceleration = 9.81;
    layoutAlgorithmParams.baseVerexWeight = 1.0;
    // Zero, and nothing else ever sets it, so a vertex's weight does not depend on how
    // many children of its colour it has. The loop counting them still runs per vertex
    // and its result is multiplied by this. The value it had before being zeroed was 0.04.
    layoutAlgorithmParams.addWeightFromChildrenCoeff = 0;
    layoutAlgorithmParams.kInitialLayoutCoeff = 1.8;
    layoutAlgorithmParams.nextLevelDownCoeffForPredicted = 0.45;
    layoutAlgorithmParams.minDistanceBetweenLevelsCoeff = 0.25;

    layoutAlgorithmParams.minRequiredEdgeAngleRequriedRad = 20 * (M_PI/180);
    layoutAlgorithmParams.minRequiredDistanceBetweenAdjacentLevels = params.minRequiredDistanceBetweenAdjacentLevels;

    layoutAlgorithmParams.sCoeff = 1.05; 
    layoutAlgorithmParams.defaultAlphaP = 0.5;
    layoutAlgorithmParams.defaultBetaP = 1.5;
    layoutAlgorithmParams.marginPadding = 0.1;
    // Zero, and nothing else ever sets it, so the divisor it feeds is always one and a
    // vertex is not pulled up by having more parents of its colour. Only the test for
    // having none at all still matters. The value it had before being zeroed was 0.1.
    layoutAlgorithmParams.pullUpCoeff = 0;


    layoutAlgorithmParams.minBoxWidthForUncoloured = 40;
    layoutAlgorithmParams.minYDistanceBetweenUncolouredLevels = 4;

    return layoutAlgorithmParams;
}

LayoutDrawer::AlgorithmParams createDefaultLayoutDrawerAlgParams() {
    return createLayoutDrawerAlgParams(LayoutDrawerTuningParams{});
}

}