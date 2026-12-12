#ifndef DATA_STRUCTURES__GRAPH_H
#define DATA_STRUCTURES__GRAPH_H

#include "Graph_Interface.h"

namespace data_structures {

class PartiallyDisabledGraph;

/// @brief Stores vertices and both directions of adjacency by vertex index.
class Graph : public GraphInterface {

public:

    friend GraphInterface;
    friend PartiallyDisabledGraph;

    using Vertex = GraphInterface::Vertex;
    using Neighbourhood = GraphInterface::Neighbourhood;
    using VertexAdjSet = std::unordered_set<uint32_t>;
    using AdjList = std::vector<VertexAdjSet>;

    /// @brief Builds the adjacency lists from a list of edges.
    Graph(uint32_t vertexCount, const ArgEdgeList& edgeList, bool isDirected = true);
    /// @brief Builds the adjacency lists from outgoing neighbours.
    Graph(uint32_t vertexCount, const ArgAdjList& adjList, bool isDirected = true);

    const Graph& getUnderlyingGraphImpl() const override {return *this;}
    Graph& getUnderlyingGraphImpl() override {return *this;}

    size_t getVertexCount() const override {return m_V.size();}
    size_t getEdgeCount() const override {
        size_t edgeCount = 0;
        for (const auto& neighbours : m_E) {
            edgeCount += neighbours.size();
        }
        return edgeCount;
    }

    bool isDirected() const override {return m_isDirected;}

    const Vertex& getVertex(uint32_t vIndex) const override {return m_V[vIndex];}
    Vertex& getVertex(uint32_t vIndex) override {return m_V[vIndex];}
    const std::vector<uint32_t>& getRootList() const override {return m_rootList;}
    const std::vector<uint32_t>& getLeavesList() const override {return m_leavesList;}

    void setLevelForVertex(uint32_t vIndex, int level) override {m_V[vIndex].level = level;}

    void addNewEdge(uint32_t uIndex, uint32_t vIndex) override {m_E[uIndex].emplace(vIndex); m_ER[vIndex].emplace(uIndex);}
    void addNewEdge(const Vertex& u, const Vertex& v) override {addNewEdge(u.index, v.index);}
    /// @brief Appends a vertex and its empty adjacency sets.
    void addNewVertex() override;

    /// @brief Removes a suffix of vertices and its incident edges.
    void removeLastNVertices(uint32_t n) override;

protected:

    void createRootsList();
    void createLeavesList();

    const VertexAdjSet& NAsVertexAdjSet(uint32_t vIndex) const override {return m_E[vIndex];}
    VertexAdjSet& NAsVertexAdjSet(uint32_t vIndex) override {return m_E[vIndex];}

    const VertexAdjSet& NRAsVertexAdjSet(uint32_t vIndex) const override {return m_ER[vIndex];}
    VertexAdjSet& NRAsVertexAdjSet(uint32_t vIndex) override {return m_ER[vIndex];}

    std::vector<Vertex> m_V;
    AdjList m_E;
    AdjList m_ER; ///< Incoming adjacency.
    bool m_isDirected;
    mutable std::vector<uint32_t> m_rootList;
    mutable std::vector<uint32_t> m_leavesList;

}; 

}

#endif 