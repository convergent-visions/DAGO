#include "assign_levels.h"

#include <stdexcept>
#include <deque>
#include <utility>

#include "../logging/boost_logging.hpp"

namespace graph_preprocessing {

/// @brief Assigns levels by processing ready vertices before deferred candidates.
void assignLevelsInGraph(GraphInterface& graph) {
    const auto& roots = graph.getRootList();
    if (roots.empty()) {
        throw std::runtime_error{"Assign levels error: graph must have at least one root"};
    }

    std::deque<std::pair<uint32_t, int>> ready;
    std::deque<std::pair<uint32_t, int>> deferred;
    for (const auto root : roots) {
        ready.emplace_back(root, 0);
    }

    std::vector<bool> shouldInspect(graph.getVertexCount(), true);
    int64_t remainingInspections = shouldInspect.size();
    std::vector<uint32_t> remainingPredecessors;
    remainingPredecessors.reserve(graph.getVertexCount());
    for (size_t index = 0; index < graph.getVertexCount(); ++index) {
        remainingPredecessors.emplace_back(graph.NR(index).size());
    }

    while (!ready.empty() || !deferred.empty()) {
        const bool fromDeferred = ready.empty();
        auto& pending = fromDeferred ? deferred : ready;
        const auto [vertex, level] = pending.front();
        pending.pop_front();
        if (fromDeferred) {
            logging::log_warning(
                "Taken out " + std::to_string(vertex) + ", level = " + std::to_string(level) +
                " from secondary (qPrim) queue when assigning levels."
            );
        }

        if (shouldInspect[vertex]) {
            shouldInspect[vertex] = false;
            graph.setLevelForVertex(vertex, level);
            for (const auto successor : graph.N(vertex)) {
                if (--remainingPredecessors[successor] == 0) {
                    ready.emplace_back(successor, level + 1);
                } else {
                    deferred.emplace_back(successor, level + 1);
                }
            }
        }

        if (--remainingInspections == 0) {
            break;
        }
    }
}

}
