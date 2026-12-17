#ifndef NET__GRPC_LAYOUT_SERVICE_H
#define NET__GRPC_LAYOUT_SERVICE_H

#include "py_to_cpp_backend.grpc.pb.h"
#include "py_to_cpp_backend.pb.h"
#include "../algorithms/Graph_Colourer.h"
#include "../algorithms/Layout_Drawer.h"
#include "../logging/boost_logging.hpp"

namespace net {

using GraphColourer = algorithms::GraphColourer;
using LayoutDrawer = algorithms::LayoutDrawer;
using Graph = data_structures::Graph;
using ColouredGraph = data_structures::ColouredGraph;

/// @brief Serves layout computation requests coming over gRPC.
class GrpcLayoutService final : public GraphLayoutService::Service {

public:

    GrpcLayoutService(
        const GraphColourer::AlgorithmParams& colouringAlgParams, 
        const LayoutDrawer::AlgorithmParams& layoutAlgParams, 
        uint32_t maxRecursionDepthInGraphColouring, 
        double defaultEpsilonInLayoutDrawing
    ) : m_colouringAlgParams{colouringAlgParams}, m_layoutAlgParams{layoutAlgParams}, 
        m_maxRecursionDepthInGraphColouring{maxRecursionDepthInGraphColouring}, 
        m_defaultEpsilonInLayoutDrawing{defaultEpsilonInLayoutDrawing} {}

    /// @brief Computes a layout and returns the status of request processing.
    grpc::Status computeGraphLayout(
        grpc::ServerContext* context, const EdgeList* edgeList, GraphLayout* response
    ) override;

private:

    /// @brief Returns the colouring and drawing parameters this request should run with.
    /// @details The service defaults, each replaced when the request carries an override.
    std::pair<GraphColourer::AlgorithmParams, LayoutDrawer::AlgorithmParams>
    resolveAlgorithmParams(const EdgeList& request) const;

    /// @brief Builds the graph, applies request parameters and writes the layout response.
    void processLayoutRequest(
        const EdgeList& request, GraphLayout& response, const std::string& graphId
    );

    GraphColourer::AlgorithmParams m_colouringAlgParams;
    LayoutDrawer::AlgorithmParams m_layoutAlgParams;
    uint32_t m_maxRecursionDepthInGraphColouring;
    double m_defaultEpsilonInLayoutDrawing;

};

}

#endif
