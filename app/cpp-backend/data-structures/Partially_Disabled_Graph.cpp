#include "Partially_Disabled_Graph.h"

#include <stdexcept>

namespace data_structures {

bool PartiallyDisabledGraph::PartiallyDisabledNeighbourhoodView::shouldIgnoreAndJumpForward(
    const PartiallyDisabledGraph::NeighbourhoodIterator& it
) const {

    // if (auto castedOwner = dynamic_cast<const PartiallyDisabledGraph*>(m_owner);
    //     castedOwner != nullptr) {

    //     return castedOwner->m_disabledFlags[*it];
    // } else {
    //     throw std::runtime_error{
    //         "Partially Disabled Neighbourhood View error: owner is not of type PartiallyDisabledGraph"
    //     };
    // }
    if (reachedEnd(it)) return false;
    return static_cast<const PartiallyDisabledGraph*>(m_owner)->m_disabledFlags[*it];
}


PartiallyDisabledGraph::PartiallyDisabledGraph(Graph* graphPtr, GraphStoringPolicy storingPolicy) try :
    m_storingPolicy{storingPolicy},
    m_disabledFlags{[graphPtr]() -> std::vector<bool>{
        if (graphPtr == nullptr) throw std::runtime_error{"PD Graph View error: Passed nullptr as graphPtr to graph view"};
        return std::vector<bool>(graphPtr->getVertexCount(), false);
    }()}, 
    m_graphView{[graphPtr, storingPolicy]() -> GraphView{
        switch (storingPolicy) {
            case GraphStoringPolicy::RAW_POINTER_NON_OWNING:
                return graphPtr;
            case GraphStoringPolicy::SHARED_POINTER:
                return std::shared_ptr<Graph>(graphPtr);
            default:
                throw std::runtime_error{"PD Graph View error: Unknown storing policy value specified"};        
        return nullptr;
        }    
    }()} {} catch (const std::runtime_error& err) {
        std::throw_with_nested(std::move(err));
    }
    
    
PartiallyDisabledGraph::PartiallyDisabledGraph(
    Graph* graphPtr, const std::vector<uint32_t>& verticesToDisable, GraphStoringPolicy storingPolicy
) : PartiallyDisabledGraph{graphPtr, storingPolicy} {
    for (const auto v : verticesToDisable) {
        m_disabledFlags[v] = true;
        // std::cout << "v: " << v << "\n"; 
    }
}


PartiallyDisabledGraph::PartiallyDisabledGraph(GraphInterface& graph, GraphImplCopyingMode graphImplCopyingMode) :
    m_graphView{nullptr} {

    PartiallyDisabledGraph* pdGraphPtr = dynamic_cast<PartiallyDisabledGraph*>(&graph);
    if (graphImplCopyingMode == GraphImplCopyingMode::DEEP_COPY) {
        m_graphView = GraphView(new Graph(graph.getUnderlyingGraphImpl()));
        m_storingPolicy = GraphStoringPolicy::RAW_POINTER_OWNING;
    } else {
        if (pdGraphPtr != nullptr) {

            if (pdGraphPtr->getGraphStroingPolicy() == GraphStoringPolicy::RAW_POINTER_OWNING) {
                Graph* graphImpl = &graph.getUnderlyingGraphImpl();
                // Allocate the control block before taking over the existing raw ownership.
                auto owner = std::make_shared<std::unique_ptr<Graph>>();
                owner->reset(graphImpl);
                const std::shared_ptr<Graph> sharedGraph(owner, graphImpl);
                pdGraphPtr->m_graphView = GraphView(sharedGraph);
                pdGraphPtr->m_storingPolicy = GraphStoringPolicy::SHARED_POINTER;
                m_graphView = GraphView(sharedGraph);
                m_storingPolicy = GraphStoringPolicy::SHARED_POINTER;
            } else {
                m_storingPolicy = pdGraphPtr->m_storingPolicy;
                m_graphView = GraphView(pdGraphPtr->m_graphView);      
            }
        } else {
            m_graphView = &graph.getUnderlyingGraphImpl();
            m_storingPolicy = GraphStoringPolicy::RAW_POINTER_NON_OWNING;
        }
    }
    if (pdGraphPtr == nullptr) {
        m_disabledFlags = std::vector<bool>(getVertexCount(), false);
        return;
    }
    m_disabledFlags = pdGraphPtr->m_disabledFlags;
}


const Graph& PartiallyDisabledGraph::getUnderlyingGraphImpl() const {
    Graph* underlyingGraphImplPtr = m_graphView.operator->();
    if (underlyingGraphImplPtr == nullptr) {
        throw std::runtime_error{"PD Graph error: stored graph pointer is nullptr"};
    }
    return *underlyingGraphImplPtr;
}


Graph& PartiallyDisabledGraph::getUnderlyingGraphImpl() {
    return const_cast<Graph&>(
        const_cast<const PartiallyDisabledGraph*>(this)->getUnderlyingGraphImpl()
    );
}


const PartiallyDisabledGraph::Neighbourhood PartiallyDisabledGraph::N(uint32_t vIndex) const {
    return PartiallyDisabledGraph::Neighbourhood(
        new PartiallyDisabledNeighbourhoodView(this, NAsVertexAdjSet(vIndex))
    );
}


PartiallyDisabledGraph::Neighbourhood PartiallyDisabledGraph::N(uint32_t vIndex) {
    return PartiallyDisabledGraph::Neighbourhood(
        new PartiallyDisabledNeighbourhoodView(this, NAsVertexAdjSet(vIndex))
    );
}


const PartiallyDisabledGraph::Neighbourhood PartiallyDisabledGraph::N(const Vertex& v) const {
    return PartiallyDisabledGraph::Neighbourhood(
        new PartiallyDisabledNeighbourhoodView(this, NAsVertexAdjSet(v.index))
    );
}


const PartiallyDisabledGraph::Neighbourhood PartiallyDisabledGraph::NR(uint32_t vIndex) const {
    return PartiallyDisabledGraph::Neighbourhood(
        new PartiallyDisabledNeighbourhoodView(this, NRAsVertexAdjSet(vIndex))
    );
}


PartiallyDisabledGraph::Neighbourhood PartiallyDisabledGraph::NR(uint32_t vIndex) {
    return PartiallyDisabledGraph::Neighbourhood(
        new PartiallyDisabledNeighbourhoodView(this, NRAsVertexAdjSet(vIndex))
    );
}


const PartiallyDisabledGraph::Neighbourhood PartiallyDisabledGraph::NR(const Vertex& v) const {
    return PartiallyDisabledGraph::Neighbourhood(
        new PartiallyDisabledNeighbourhoodView(this, NRAsVertexAdjSet(v.index))
    );
}


std::vector<uint32_t> PartiallyDisabledGraph::getDisabledVerticesList() const {
    std::vector<uint32_t> disabledVerticesList;
    size_t disabledVerticesCount = 0;
    for (const auto d : m_disabledFlags) if (d) ++disabledVerticesCount; 
    disabledVerticesList.reserve(disabledVerticesCount);
    for (size_t u=0; u<m_disabledFlags.size(); ++u) {
        if (m_disabledFlags[u]) disabledVerticesList.emplace_back(u);
    }

    return disabledVerticesList;
}


void PartiallyDisabledGraph::disableVertices(const std::vector<uint32_t>& verticesToDisable) {
    for (const auto v : verticesToDisable) m_disabledFlags[v] = true;
}


void PartiallyDisabledGraph::enableVertices(const std::vector<uint32_t>& verticesToEnable) {
    for (const auto v : verticesToEnable) m_disabledFlags[v] = false;
}


void PartiallyDisabledGraph::changeStateOfVertices(const std::vector<std::pair<uint32_t, bool>>& newVerticesState) {
    for (const auto [v, newState] : newVerticesState) {
        m_disabledFlags[v] = newState;
    }
}


PartiallyDisabledGraph::~PartiallyDisabledGraph() {
    if (m_storingPolicy == GraphStoringPolicy::RAW_POINTER_OWNING) {
        delete m_graphView.operator->();
    }
}


/// @brief Rebuilds the root list of the underlying graph from the enabled predecessors.
/// @details Every call rescans all the vertices; nothing tracks whether that is needed.
void PartiallyDisabledGraph::recomputeRootsIfNeeded() const {
    auto& rootList = const_cast<Graph&>(getUnderlyingGraphImpl()).m_rootList;
    rootList.clear();
    const uint32_t vertexCount = getVertexCount();
    for (uint32_t uIndex = 0; uIndex < vertexCount; ++uIndex) {
        if (NR(uIndex).size() == 0) rootList.emplace_back(uIndex);
    }
}


Graph* PartiallyDisabledGraph::GraphView::operator->() const {
    const auto& storage = static_cast<const BaseClass&>(*this);
    if (const auto* borrowed = std::get_if<Graph*>(&storage)) {
        return *borrowed;
    }
    return std::get<std::shared_ptr<Graph>>(storage).get();
}

}
