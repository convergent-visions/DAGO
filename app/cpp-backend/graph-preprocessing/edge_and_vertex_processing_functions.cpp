#include "edge_and_vertex_processing_functions.h"

namespace graph_preprocessing {

namespace {

using data_structures::shouldSkipVertex;

/// @brief Returns how many levels the graph spans, counting from level zero.
/// @param errorPrefix Opens the message of the exception thrown for a vertex with no level.
/// @throws std::runtime_error if a vertex the graph does not skip has no level computed.
uint32_t countLevels(const GraphInterface& graph, const char* errorPrefix) {
    const size_t vertexCount = graph.getVertexCount();
    uint32_t numberOfLevels = 0;
    for (size_t uIndex = 0; uIndex < vertexCount; ++uIndex) {
        if (shouldSkipVertex(graph, uIndex)) continue;
        const auto& u = graph.getVertex(uIndex);
        if (!u.seeIfLevelComputed()) {
            throw std::runtime_error{
                errorPrefix + std::to_string(uIndex) + " does not have its level computed"
            };
        }
        numberOfLevels = std::max(numberOfLevels, static_cast<uint32_t>(u.level + 1));
    }
    return numberOfLevels;
}

/// @brief Borrows every group of `arrayOfArrays` once, in index order.
/// @details The views stay valid as long as the container does, which lets a filling loop
///          address a group by index without asking for a view each time.
template <typename T>
std::vector<typename ArrayOfArrays<T>::NestedArrayView> borrowAllGroups(
    ArrayOfArrays<T>& arrayOfArrays
) {
    const size_t numberOfGroups = arrayOfArrays.getNumberOfNestedArrays();
    std::vector<typename ArrayOfArrays<T>::NestedArrayView> groupViews;
    groupViews.reserve(numberOfGroups);
    for (size_t groupIndex = 0; groupIndex < numberOfGroups; ++groupIndex) {
        groupViews.emplace_back(arrayOfArrays.getNestedArrayView(groupIndex));
    }
    return groupViews;
}

/// @brief Counts, group by group, the entries for which `isEnabled` holds.
template <typename T, typename IsEnabled>
std::vector<size_t> countEnabledPerGroup(ArrayOfArraysInterface<T>& groups, IsEnabled isEnabled) {
    const size_t numberOfGroups = groups.getNumberOfNestedArrays();
    std::vector<size_t> enabledCounts;
    enabledCounts.reserve(numberOfGroups);
    for (size_t groupIndex = 0; groupIndex < numberOfGroups; ++groupIndex) {
        auto groupView = groups.getNestedArrayView(groupIndex);
        const size_t groupSize = groupView.size();
        size_t enabledCount = 0;
        for (size_t entryIndex = 0; entryIndex < groupSize; ++entryIndex) {
            if (isEnabled(groupView[entryIndex])) ++enabledCount;
        }
        enabledCounts.emplace_back(enabledCount);
    }
    return enabledCounts;
}

/// @brief Moves the entries for which `isEnabled` holds into a container of their own.
/// @details Every entry taken is dropped from `erodingGroups` by swapping the last entry of
///          its group into the gap, so the groups left behind lose their order. The result is
///          sized to the exact number of entries taken.
template <typename T, typename IsEnabled>
ArrayOfArrays<T> takeEnabledEntries(ArrayOfArraysInterface<T>& erodingGroups, IsEnabled isEnabled) {
    const std::vector<size_t> enabledCounts = countEnabledPerGroup(erodingGroups, isEnabled);
    const size_t numberOfGroups = erodingGroups.getNumberOfNestedArrays();
    ArrayOfArrays<T> enabledEntries(std::vector<size_t>(numberOfGroups, 0), enabledCounts);
    for (size_t groupIndex = 0; groupIndex < numberOfGroups; ++groupIndex) {
        auto enabledView = enabledEntries.getNestedArrayView(groupIndex);
        auto erodingView = erodingGroups.getNestedArrayView(groupIndex);
        size_t groupSize = erodingView.size();
        size_t entryIndex = 0;
        while (entryIndex < groupSize) {
            const T entry = erodingView[entryIndex];
            if (!isEnabled(entry)) {
                ++entryIndex;
                continue;
            }
            enabledView.emplace_back(entry);
            erodingView.eraseBySwappingWithLast(entryIndex);
            groupSize = erodingView.size();
        }
    }
    return enabledEntries;
}

/// @brief Counts the disputable edges of each level, that is the edges reaching a vertex
///        with more than one predecessor.
std::vector<size_t> findDisputableEdgesPerLevelCounts(const GraphInterface& graph) {
    std::vector<size_t> disputableEdgesPerLevelCounts(
        countLevels(graph, "Disputable edge finding error: vertice with index"), 0
    );
    const size_t vertexCount = graph.getVertexCount();
    for (uint32_t uIndex = 0; uIndex < vertexCount; ++uIndex) {
        if (shouldSkipVertex(graph, uIndex)) continue;
        const auto Nru = graph.NR(uIndex);
        if (Nru.size() <= 1) continue;
        for (const auto wIndex : Nru) {
            ++disputableEdgesPerLevelCounts[graph.getVertex(wIndex).level];
        }
    }
    return disputableEdgesPerLevelCounts;
}

/// @brief Counts the vertices of each level, skipping the ones the graph disables.
std::vector<size_t> findVerticesPerLevelsCounts(const GraphInterface& graph) {
    std::vector<size_t> verticesPerLevelsCounts(
        countLevels(graph, "Vs per levels finding error: vertice with index "), 0
    );
    const size_t vertexCount = graph.getVertexCount();
    for (size_t uIndex = 0; uIndex < vertexCount; ++uIndex) {
        if (shouldSkipVertex(graph, uIndex)) continue;
        ++verticesPerLevelsCounts[graph.getVertex(uIndex).level];
    }
    return verticesPerLevelsCounts;
}

/// @brief Counts the vertices of each level within a subset, levels taken from the graph.
std::vector<size_t> findVerticesPerLevelsCounts(
    const std::vector<uint32_t>& verticesSubset, const GraphInterface& graph
) {
    uint32_t numberOfLevels = 0;
    for (const uint32_t vIndex : verticesSubset) {
        if (shouldSkipVertex(graph, vIndex)) continue;
        numberOfLevels = std::max(
            numberOfLevels, static_cast<uint32_t>(graph.getVertex(vIndex).level + 1)
        );
    }
    std::vector<size_t> verticesPerLevelCounts(numberOfLevels, 0);
    for (const uint32_t vIndex : verticesSubset) {
        if (shouldSkipVertex(graph, vIndex)) continue;
        ++verticesPerLevelCounts[graph.getVertex(vIndex).level];
    }
    return verticesPerLevelCounts;
}

}


ArrayOfArrays<Edge> findDisputableEdgesPerLevel(const GraphInterface& graph) {
    const std::vector<size_t> disputableEdgesPerLevelCounts =
        findDisputableEdgesPerLevelCounts(graph);
    ArrayOfArrays<Edge> disputableEdgesPerLevel(
        std::vector<size_t>(disputableEdgesPerLevelCounts.size(), 0), disputableEdgesPerLevelCounts
    );
    auto levelViews = borrowAllGroups(disputableEdgesPerLevel);

    const size_t vertexCount = graph.getVertexCount();
    for (uint32_t uIndex = 0; uIndex < vertexCount; ++uIndex) {
        if (shouldSkipVertex(graph, uIndex)) continue;
        const auto Nru = graph.NR(uIndex);
        if (Nru.size() <= 1) continue;
        for (const auto wIndex : Nru) {
            levelViews[graph.getVertex(wIndex).level].push_back({wIndex, uIndex});
        }
    }

    return disputableEdgesPerLevel;
}


ArrayOfArrays<uint32_t> findVerticesPerLevels(const GraphInterface& graph) {
    const std::vector<size_t> verticesPerLevelsCounts = findVerticesPerLevelsCounts(graph);
    ArrayOfArrays<uint32_t> verticesPerLevels(
        std::vector<size_t>(verticesPerLevelsCounts.size(), 0), verticesPerLevelsCounts
    );
    auto levelViews = borrowAllGroups(verticesPerLevels);

    const size_t vertexCount = graph.getVertexCount();
    for (uint32_t uIndex = 0; uIndex < vertexCount; ++uIndex) {
        if (shouldSkipVertex(graph, uIndex)) continue;
        levelViews[graph.getVertex(uIndex).level].push_back(uIndex);
    }

    return verticesPerLevels;
}


ArrayOfArrays<uint32_t> findVerticesPerLevels(
    const std::vector<uint32_t>& verticesSubset, const GraphInterface& graph
) {
    std::vector<size_t> verticesPerLevelCounts =
        findVerticesPerLevelsCounts(verticesSubset, graph);

    // The subset usually starts well above level zero, and the levels below it would stay
    // empty, so the result is shifted down to begin at the lowest level the subset occupies.
    size_t levelOffset = 0;
    while (levelOffset < verticesPerLevelCounts.size() && verticesPerLevelCounts[levelOffset] == 0) {
        ++levelOffset;
    }
    verticesPerLevelCounts.erase(
        verticesPerLevelCounts.begin(), std::next(verticesPerLevelCounts.begin(), levelOffset)
    );

    ArrayOfArrays<uint32_t> verticesPerLevel(
        std::vector<size_t>(verticesPerLevelCounts.size(), 0), verticesPerLevelCounts
    );
    auto levelViews = borrowAllGroups(verticesPerLevel);

    for (const uint32_t vIndex : verticesSubset) {
        if (shouldSkipVertex(graph, vIndex)) continue;
        levelViews[graph.getVertex(vIndex).level - levelOffset].push_back(vIndex);
    }

    return verticesPerLevel;
}


ArrayOfArrays<Edge> findEnabledDisputableEdgesFromErodingContainer(
    ArrayOfArraysInterface<Edge>& erodingDisputableEdgesPerLevel, 
    const GraphInterface& graph
) {
    return takeEnabledEntries(erodingDisputableEdgesPerLevel, [&graph](const Edge& edge) {
        return !shouldSkipVertex(graph, edge.first) && !shouldSkipVertex(graph, edge.second);
    });
}


ArrayOfArrays<uint32_t> findEnabledVerticesFromErodingContainer(
    ArrayOfArraysInterface<uint32_t>& erodingVerticesPerLevel, 
    const GraphInterface& graph
) {
    return takeEnabledEntries(erodingVerticesPerLevel, [&graph](uint32_t vIndex) {
        return !shouldSkipVertex(graph, vIndex);
    });
}

}
