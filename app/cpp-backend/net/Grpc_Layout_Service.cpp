#include "Grpc_Layout_Service.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>
#include <boost/filesystem.hpp>
#include <boost/uuid/uuid.hpp>
#include <boost/uuid/uuid_generators.hpp>
#include <boost/uuid/uuid_io.hpp>

#include "../graph-preprocessing/assign_levels.h"
#include "../utils/input_generation_for_qap.h"

#include "../algorithms/algorithm_params_creation.hpp"


namespace net {

namespace {

using ColourHierarchyNode = GraphColourer::ColourHierarchyNode;

constexpr std::string_view qapSolverScriptPath = "/app/py_qap_solving_scripts/biq_bin_qap_solver.py";
constexpr char qapMappingSeparator = '>';

/// @brief Converts the RPC colouring overrides to effective algorithm parameters.
GraphColourer::AlgorithmParams makeColouringParams(const GraphColourerParams& overrides) {
    algorithms::GraphColourerTuningParams params;
    params.dEdgesThresholdCoeff = overrides.d_edges_threshold_coeff();
    params.minCumCountOfVertices = overrides.min_cum_count_of_vertices();
    params.mergeCommonVerticesThreshold = overrides.merge_common_vertices_threshold();
    params.minNumberOfVerticesAtStartingLevel = overrides.min_number_of_vertices_at_starting_level();
    return algorithms::createGraphColourerAlgParams(params);
}

/// @brief Converts the RPC drawing overrides to effective algorithm parameters.
LayoutDrawer::AlgorithmParams makeDrawingParams(const LayoutDrawerParams& overrides) {
    algorithms::LayoutDrawerTuningParams params;
    params.xInterspringWeight = overrides.x_interspring_weight();
    params.xInterspringPower = overrides.x_interspring_power();
    params.interspringUpwardsTransferCoeff = overrides.interspring_upwards_transfer_coeff();
    params.boxWidthCoeff = overrides.box_width_coeff();
    params.noiseIntervalWidthPercentage = overrides.noise_interval_width_percentage();
    params.nestedColourChildPadding = overrides.nested_colour_child_padding();
    params.minRequiredDistanceBetweenAdjacentLevels =
        overrides.min_required_distance_between_adjacent_levels();
    return algorithms::createLayoutDrawerAlgParams(params);
}

/// @brief Removes the QAP input file once request processing leaves its scope.
struct QapInputFileRemover {
    const boost::filesystem::path& path;

    ~QapInputFileRemover() {
        boost::system::error_code error;
        boost::filesystem::remove(path, error);
    }
};

/// @brief Writes one indented line per colour of the hierarchy, deepest children last.
void writeColourHierarchy(
    std::ostream& outputStream, const ColourHierarchyNode& colourHierarchyNode, uint32_t indent = 1
) {
    outputStream << std::string(indent, '-') << " " << colourHierarchyNode.colour << "\n";
    for (const auto& colourNodeChildPtr : colourHierarchyNode.childrenPtrs) {
        writeColourHierarchy(outputStream, *colourNodeChildPtr, indent + 1);
    }
}

/// @brief Appends a human readable dump of the hierarchy and of the vertices of every colour.
void appendColourHierarchyDescription(
    const ColourHierarchyNode& colourHierarchyNode, std::string& description, uint32_t indent = 1
) {
    description += " ";
    description.append(indent, '-');
    description += " " + std::to_string(colourHierarchyNode.colour);
    description += " vertices: [";
    bool isFirstVertex = true;
    for (const uint32_t vIndex : colourHierarchyNode.verticesOfColour) {
        if (!isFirstVertex) description += ", ";
        description += std::to_string(vIndex);
        isFirstVertex = false;
    }
    description += "]\n";

    for (const auto& childNodePtr : colourHierarchyNode.childrenPtrs) {
        appendColourHierarchyDescription(*childNodePtr, description, indent + 1);
    }
}

/// @brief Builds the dump of the whole hierarchy; only called when a sink accepts the record.
std::string describeColourHierarchy(const ColourHierarchyNode& colourHierarchyRoot) {
    std::string description;
    appendColourHierarchyDescription(colourHierarchyRoot, description);
    return description;
}

/// @brief Indexes every node of the hierarchy by the colour it currently carries.
void collectColourHierarchyNodesByColour(
    ColourHierarchyNode& colourHierarchyNode, std::vector<ColourHierarchyNode*>& nodesByColour
) {
    nodesByColour[colourHierarchyNode.colour] = &colourHierarchyNode;
    for (const auto& colourNodeChildPtr : colourHierarchyNode.childrenPtrs) {
        collectColourHierarchyNodesByColour(*colourNodeChildPtr, nodesByColour);
    }
}

/// @brief Restores the ascending colour order of the children after a recolouring.
void sortChildrenByColourRecursively(ColourHierarchyNode& colourHierarchyNode) {
    if (colourHierarchyNode.childrenPtrs.size() > 1) {
        std::sort(
            colourHierarchyNode.childrenPtrs.begin(),
            colourHierarchyNode.childrenPtrs.end(),
            [](
                const std::unique_ptr<ColourHierarchyNode>& firstChildNodePtr,
                const std::unique_ptr<ColourHierarchyNode>& secondChildNodePtr
            ) {
                return firstChildNodePtr->colour < secondChildNodePtr->colour;
            }
        );
    }

    for (auto& colourChildPtr : colourHierarchyNode.childrenPtrs) {
        sortChildrenByColourRecursively(*colourChildPtr);
    }
}

/// @brief Closes a pipe opened by popen.
/// @details A type rather than `decltype(&pclose)`, whose attributes a template
///          argument cannot carry. unique_ptr never calls this with a null pipe.
struct PipeCloser {
    void operator()(FILE* pipe) const { pclose(pipe); }
};


/// @brief Runs the QAP solver script and returns whatever it printed, or nothing on failure.
std::optional<std::string> runQapSolverScript(const std::string& qapInputFilePath) {
    const std::string command =
        "python3 " + std::string(qapSolverScriptPath) + " " + qapInputFilePath;

    const std::unique_ptr<FILE, PipeCloser> qapPipe(popen(command.c_str(), "r"));
    if (!qapPipe) {
        logging::log_warning("Skipping QAP as something went wrong...");
        return std::nullopt;
    }

    std::array<char, 1024> buffer = {0};
    std::string readBytes;
    while (fgets(buffer.data(), buffer.size(), qapPipe.get()) != nullptr) {
        readBytes += buffer.data();
    }
    return readBytes;
}

/// @brief Reads the "oldColour>newColour" pairs the solver printed, in the order it printed them.
std::vector<std::pair<uint32_t, uint32_t>> parseQapColourMapping(const std::string& solverOutput) {
    std::vector<std::pair<uint32_t, uint32_t>> colourMapping;
    std::stringstream solverOutputStream(solverOutput);
    std::string mapping;
    while (solverOutputStream >> mapping) {
        const size_t separatorPosition = mapping.find(qapMappingSeparator);
        if (separatorPosition == std::string::npos) {
            logging::log_warning("Ignoring malformed QAP colour mapping: " + mapping + ".");
            continue;
        }
        colourMapping.emplace_back(
            std::stoi(mapping.substr(0, separatorPosition)),
            std::stoi(mapping.substr(separatorPosition + 1))
        );
    }
    return colourMapping;
}

/// @brief Joins the colour mapping back into the "a>b, c>d" form used by the log record.
std::string describeColourMapping(const std::vector<std::pair<uint32_t, uint32_t>>& colourMapping) {
    std::string description;
    for (const auto& [previousColour, newColour] : colourMapping) {
        if (!description.empty()) description += ", ";
        description += std::to_string(previousColour);
        description += qapMappingSeparator;
        description += std::to_string(newColour);
    }
    return description;
}

/// @brief Applies the colour mapping returned by the external QAP solver.
void recolourGraphWithQapResult(
    ColouredGraph& graph, ColourHierarchyNode& colourHierarchyRoot, const std::string& qapInputFilePath
) {
    const auto solverOutput = runQapSolverScript(qapInputFilePath);
    if (!solverOutput.has_value()) return;

    const auto colourMapping = parseQapColourMapping(*solverOutput);

    uint32_t maxColourIndex = 0;
    for (const auto& mapping : colourMapping) {
        maxColourIndex = std::max(maxColourIndex, mapping.first);
    }

    std::vector<ColourHierarchyNode*> nodesByColour(maxColourIndex + 1, nullptr);
    collectColourHierarchyNodesByColour(colourHierarchyRoot, nodesByColour);

    for (const auto& [previousColour, newColour] : colourMapping) {
        ColourHierarchyNode& recolouredNode = *nodesByColour[previousColour];
        recolouredNode.colour = newColour;
        for (const uint32_t vIndex : recolouredNode.verticesOfColour) {
            graph.setVertexColour(vIndex, newColour);
        }
    }

    logging::log_debug([&] { return "Recolouring in graph: " + describeColourMapping(colourMapping) + "."; });
    sortChildrenByColourRecursively(colourHierarchyRoot);
}

/// @brief Writes the hierarchy and the interaction matrix for the external QAP solver, then runs it.
void orderColoursWithQap(ColouredGraph& graph, ColourHierarchyNode& colourHierarchyRoot) {
    boost::uuids::random_generator generateUuid;
    const auto qapInputFilePath =
        boost::filesystem::temp_directory_path() /
        boost::filesystem::unique_path("temp-" + boost::uuids::to_string(generateUuid()));

    const QapInputFileRemover removeQapInputFile{qapInputFilePath};
    {
        std::ofstream qapInputFile(qapInputFilePath.string());
        writeColourHierarchy(qapInputFile, colourHierarchyRoot);
        auto [F, FPrim] = utils::createFMatricesForColoursQAP(colourHierarchyRoot, graph);

        qapInputFile << "\n";
        qapInputFile << F.getRowCount() << " " << F.getColCount() << "\n";
        qapInputFile << "\n";

        const size_t rowCount = F.getRowCount();
        for (size_t i = 0; i < rowCount; ++i) {
            auto& Fi = F.getIthRow(i);
            for (auto it = Fi.begin(); it != Fi.end(); ++it) {
                const auto [j, fij] = it.getIndexAndValuePtr();
                if (*fij != 0) {
                    qapInputFile << "F " << i << " " << j << " " << *fij << "\n";
                }
            }
        }
    }

    recolourGraphWithQapResult(graph, colourHierarchyRoot, qapInputFilePath.string());
}

/// @brief Mirrors the layout, so that the topological levels grow downwards.
void flipYCoordinates(std::vector<std::pair<double, double>>& graphLayout) {
    for (auto& [x, y] : graphLayout) y = -y;
}

/// @brief Adds the absolute axis minima and their padding to each position.
void pushLayoutToFirstQuarterOfCartesianSpace(
    std::vector<std::pair<double, double>>& graphLayout, double xPadding = 0.25, double yPadding = 0.25
) {
    if (xPadding < 0 || yPadding < 0) {
        throw std::runtime_error{
            "Push Layout to 1st Quarter of Cartesian Space error: both xPadding and yPadding must be positive"
        };
    }

    double minX = std::numeric_limits<double>::max();
    double minY = std::numeric_limits<double>::max();
    for (const auto& [x, y] : graphLayout) {
        minX = std::min(minX, x);
        minY = std::min(minY, y);
    }

    const double offsetX = std::abs(minX) + xPadding;
    const double offsetY = std::abs(minY) + yPadding;
    for (auto& [x, y] : graphLayout) {
        x += offsetX;
        y += offsetY;
    }
}

/// @brief Copies the request's edges out and works out how many vertices they need.
/// @details The count starts at the request's own num_vertices and grows to cover any
///          endpoint beyond it.
/// @throws std::runtime_error if an endpoint is too large for any vertex count to cover
///         it. The count is worked out in 64 bits for that reason: computing
///         `endpoint + 1` in 32 bits wraps to zero at the largest representable index,
///         which left the count too small while the edge was still stored, and the
///         graph built from that pair then wrote outside its adjacency list. One such
///         request segfaulted the service.
uint32_t collectEdgesFromRequest(const EdgeList& request, data_structures::ArgEdgeList& edges) {
    edges.reserve(request.edges_size());

    uint32_t numberOfVertices = request.num_vertices();
    for (const auto& edge : request.edges()) {
        const uint32_t source = edge.srcvertexindex();
        const uint32_t destination = edge.destvertexindex();
        const uint32_t largestEndpoint = std::max(source, destination);
        const uint64_t verticesNeeded = static_cast<uint64_t>(largestEndpoint) + 1;
        if (verticesNeeded > std::numeric_limits<uint32_t>::max()) {
            throw std::runtime_error{
                "Layout service error: edge endpoint " + std::to_string(largestEndpoint)
                + " is too large for any vertex count to cover"
            };
        }
        numberOfVertices = std::max(numberOfVertices, static_cast<uint32_t>(verticesNeeded));
        edges.emplace_back(source, destination);
    }
    return numberOfVertices;
}


/// @brief Runs the QAP ordering when the graph came out with colours to order.
void orderColoursIfAnyExist(
    ColouredGraph& graph, ColourHierarchyNode& colourHierarchyRoot, const std::string& graphId
) {
    if (colourHierarchyRoot.childrenPtrs.empty()) return;

    logging::log_trace([&graphId] {
        return "Preparing to run QAP for graph with id = " + graphId + "...";
    });
    logging::log_info([&] {
        return "Colour hierarchy structure before QAP for graph with id = " +
            graphId + ":\n" + describeColourHierarchy(colourHierarchyRoot) + ".";
    });

    orderColoursWithQap(graph, colourHierarchyRoot);

    logging::log_info([&graphId] {
        return "Ran QAP for graph with id = " + graphId + ".";
    });
    logging::log_info([&] {
        return "Result colour hierarchy structure for graph with id = " + graphId + ":\n" +
            describeColourHierarchy(colourHierarchyRoot) + ".";
    });
}


/// @brief Drops the helper colour roots and moves the layout into the first quadrant.
void finalisePositions(
    std::vector<std::pair<double, double>>& positions,
    uint32_t numberOfVertices,
    const std::string& graphId
) {
    logging::log_trace([&graphId] {
        return "Trimming helper colour roots for " + graphId + ".";
    });
    // Trimming vertices that may have been added as helper colour roots
    positions.resize(numberOfVertices);
    logging::log_debug([&graphId] {
        return "Trimmed helper colour roots for " + graphId + ".";
    });

    flipYCoordinates(positions);
    pushLayoutToFirstQuarterOfCartesianSpace(positions);
}


/// @brief Writes the computed positions into the response, replacing whatever was there.
void writePositionsToResponse(
    const std::vector<std::pair<double, double>>& positions, GraphLayout& response
) {
    response.clear_layoutpositions();
    for (const auto& [x, y] : positions) {
        CartesianCoord* newLayoutPositionPtr = response.add_layoutpositions();
        newLayoutPositionPtr->set_x(x);
        newLayoutPositionPtr->set_y(y);
    }
}

}

grpc::Status GrpcLayoutService::computeGraphLayout(
    grpc::ServerContext*, const EdgeList* edgeList, GraphLayout* response
) {
    constexpr size_t graphIdLength = 7;
    boost::uuids::random_generator generateId;
    const auto graphId = boost::uuids::to_string(generateId()).substr(0, graphIdLength);
    logging::log_info("Layout service generated an id for graph: " + graphId + ".");

    bool computationSuccessful = false;

    // The request runs on an own thread, so that the recursive layout stages get a full stack.
    std::thread executionThread([this, edgeList, response, &graphId, &computationSuccessful] {
        try {
            processLayoutRequest(*edgeList, *response, graphId);
            computationSuccessful = true;
        } catch (const std::exception& error) {
            logging::log_error(
                "An error occurred when trying to compute layout for graph with id = "
                + graphId + ": " + error.what()
            );
        }
    });
    executionThread.join();

    return computationSuccessful ? grpc::Status::OK : grpc::Status::CANCELLED;
}


std::pair<GraphColourer::AlgorithmParams, LayoutDrawer::AlgorithmParams>
GrpcLayoutService::resolveAlgorithmParams(const EdgeList& request) const {
    auto colouringAlgParams = m_colouringAlgParams;
    auto layoutAlgParams = m_layoutAlgParams;
    if (!request.has_layout_params()) return {colouringAlgParams, layoutAlgParams};

    const auto& overrides = request.layout_params();
    if (overrides.has_graph_colourer()) {
        colouringAlgParams = makeColouringParams(overrides.graph_colourer());
    }
    if (overrides.has_layout_drawer()) {
        layoutAlgParams = makeDrawingParams(overrides.layout_drawer());
    }
    return {colouringAlgParams, layoutAlgParams};
}


void GrpcLayoutService::processLayoutRequest(
    const EdgeList& request, GraphLayout& response, const std::string& graphId
) {
    data_structures::ArgEdgeList edges;
    const uint32_t numberOfVertices = collectEdgesFromRequest(request, edges);
    logging::log_info([&] {
        return
            "Layout service received new rpc call for a graph with "
            + std::to_string(numberOfVertices) + " vertices and "
            + std::to_string(edges.size()) + " edges.";
    });

    Graph graph(numberOfVertices, edges);

    logging::log_trace([&graphId] {
        return "Assigning levels in graph with id = " + graphId + "...";
    });
    graph_preprocessing::assignLevelsInGraph(graph);
    logging::log_debug([&graphId] {
        return "Assigned levels in graph with id = " + graphId + ".";
    });

    const auto [colouringAlgParams, layoutAlgParams] = resolveAlgorithmParams(request);

    logging::log_trace([&graphId] {
        return "Colouring vertices in graph with id = " + graphId + "...";
    });
    GraphColourer graphColourer(colouringAlgParams);
    graphColourer.setLogGraphId(graphId);
    auto&& [colouredGraph, colourHierarchyRootPtr] = graphColourer.assignColoursToGraph(
        graph, true, m_maxRecursionDepthInGraphColouring
    );
    logging::log_info([&graphId] {
        return "Concluded colouring vertices in graph with id = " + graphId + ".";
    });

    orderColoursIfAnyExist(colouredGraph, *colourHierarchyRootPtr, graphId);

    logging::log_trace([&graphId] {
        return "Computing layout for graph with id = " + graphId + "...";
    });
    LayoutDrawer layoutDrawer(layoutAlgParams);
    layoutDrawer.setLogGraphId(graphId);
    auto positions = layoutDrawer.findLayoutForGraph(
        colouredGraph, *colourHierarchyRootPtr, m_defaultEpsilonInLayoutDrawing
    );

    finalisePositions(positions, numberOfVertices, graphId);
    logging::log_info([&graphId] {
        return "Computed layout for graph with id = " + graphId + ".";
    });

    writePositionsToResponse(positions, response);
    logging::log_info([&graphId] {
        return "Finished processing layout computation rpc for graph with id = " + graphId + ".";
    });
}

}
