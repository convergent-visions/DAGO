#include "Graph_Interface.h"

#include "Graph.h"
#include "Coloured_Graph.h"

namespace data_structures {

using NeighbourhoodIterator = GraphInterface::NeighbourhoodIterator;      


bool NeighbourhoodIterator::operator!=(const NeighbourhoodIterator& otherBaseNeighbourhoodIt) const {
    return m_it != otherBaseNeighbourhoodIt.m_it;
}


bool NeighbourhoodIterator::operator==(const NeighbourhoodIterator& otherBaseNeighbourhoodIt) const {
    return m_it == otherBaseNeighbourhoodIt.m_it;
}


NeighbourhoodIterator& NeighbourhoodIterator::operator++() {
    do {
        ++m_it;
    } while (m_owner->shouldIgnoreAndJumpForward(*this));
    return *this;
}


NeighbourhoodIterator NeighbourhoodIterator::operator++(int) {
    auto previous = *this;
    ++(*this);
    return previous;
}


NeighbourhoodIterator::NeighbourhoodIterator(
    const BaseNeighbourhoodView* owner, VertexAdjSet::const_iterator position
) : m_owner{owner}, m_it{position} {}


const GraphInterface::Neighbourhood GraphInterface::N(uint32_t vIndex) const {
    return GraphInterface::Neighbourhood(
        new BaseNeighbourhoodView(this, NAsVertexAdjSet(vIndex))
    );
}


GraphInterface::Neighbourhood GraphInterface::N(uint32_t vIndex) {
    return GraphInterface::Neighbourhood(
        new BaseNeighbourhoodView(this, NAsVertexAdjSet(vIndex))
    );
}


const GraphInterface::Neighbourhood GraphInterface::N(const Vertex& v) const {
    return GraphInterface::Neighbourhood(
        new BaseNeighbourhoodView(this, NAsVertexAdjSet(v.index))
    );
}


const GraphInterface::Neighbourhood GraphInterface::NR(uint32_t vIndex) const {
    return GraphInterface::Neighbourhood(
        new BaseNeighbourhoodView(this, NRAsVertexAdjSet(vIndex))
    );
}


GraphInterface::Neighbourhood GraphInterface::NR(uint32_t vIndex) {
    return GraphInterface::Neighbourhood(
        new BaseNeighbourhoodView(this, NRAsVertexAdjSet(vIndex))
    );
}


const GraphInterface::Neighbourhood GraphInterface::NR(const Vertex& v) const {
    return GraphInterface::Neighbourhood(
        new BaseNeighbourhoodView(this, NRAsVertexAdjSet(v.index))
    );
}


const GraphInterface::VertexAdjSet& GraphInterface::NAsVertexAdjSet(uint32_t vIndex) const {
    return getUnderlyingGraphImpl().NAsVertexAdjSet(vIndex);
}

    
GraphInterface::VertexAdjSet& GraphInterface::NAsVertexAdjSet(uint32_t vIndex) {
    return getUnderlyingGraphImpl().NAsVertexAdjSet(vIndex);
}


const GraphInterface::VertexAdjSet& GraphInterface::NRAsVertexAdjSet(uint32_t vIndex) const {
    return getUnderlyingGraphImpl().NRAsVertexAdjSet(vIndex);
}


GraphInterface::VertexAdjSet& GraphInterface::NRAsVertexAdjSet(uint32_t vIndex) {
    return getUnderlyingGraphImpl().NRAsVertexAdjSet(vIndex);
}

}
