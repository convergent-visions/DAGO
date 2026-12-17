#include "Graph.h"

#include <stdexcept>

namespace data_structures {

Graph::Graph(uint32_t vertexCount, const ArgEdgeList& edgeList) : GraphInterface{} {
    m_V.reserve(vertexCount);
    for (uint32_t uIndex = 0; uIndex < vertexCount; ++uIndex) {
        m_V.emplace_back(uIndex);
    }

    m_E = AdjList(vertexCount, VertexAdjSet{});
    m_ER = AdjList(vertexCount, VertexAdjSet{});
    for (const auto& [uIndex, vIndex] : edgeList) {
        m_E[uIndex].emplace(vIndex);
        m_ER[vIndex].emplace(uIndex);
    }

    createRootsList();
}


void Graph::addNewVertex() {
    m_V.emplace_back(m_V.size());
    m_E.emplace_back();
    m_ER.emplace_back();
}


void Graph::removeLastNVertices(uint32_t n) {
    uint32_t vertexCountBeforeRemoval = m_V.size();
    if (n >= vertexCountBeforeRemoval) {
        throw std::runtime_error{
            "Graph error: cannot remove more vertices than the graph has overall"
        };
    }

    uint32_t startingIndex = vertexCountBeforeRemoval - n;
    for (uint32_t uIndex=startingIndex; uIndex<vertexCountBeforeRemoval; ++uIndex) {
        auto Nu = N(uIndex);
        for (uint32_t vIndex : Nu) {
            if (vIndex >= startingIndex) continue;
            else m_ER[vIndex].erase(uIndex);
        }

        auto Nru = NR(uIndex);
        for (uint32_t wIndex : Nru) {
            if (wIndex >= startingIndex) continue;
            else m_E[wIndex].erase(uIndex);
        }
    }

    m_V.resize(startingIndex);
    m_E.resize(startingIndex);
    m_ER.resize(startingIndex);
}



void Graph::createRootsList() {
    m_rootList.clear();
    size_t rootCount = 0;
    for (size_t u=0; u<m_V.size(); ++u) {
        if (m_ER[u].empty()) ++rootCount;
    }
    m_rootList.reserve(rootCount);
    for (size_t u=0; u<m_V.size(); ++u) {
        if (m_ER[u].empty()) m_rootList.emplace_back(u);
    }
}



}