#include <array>
#include <csignal>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <boost/program_options.hpp>
#include <grpcpp/server_builder.h>

#include "data-structures/Graph.h"
#include "data-structures/Coloured_Graph.h"
#include "graph-preprocessing/assign_levels.h"
#include "graph-preprocessing/edge_and_vertex_processing_functions.h"
#include "algorithms/Graph_Colourer.h"
#include "algorithms/Layout_Drawer.h"
#include "utils/input_generation_for_qap.h"
#include "net/Grpc_Layout_Service.hpp"
#include "algorithms/algorithm_params_creation.hpp"

using namespace data_structures;
using namespace graph_preprocessing;
using namespace algorithms;
using namespace utils;
using namespace net;

namespace po = boost::program_options;

/// @brief The signal that asked the service to stop, or zero while it should run.
/// @details volatile sig_atomic_t because a signal handler writes it, and that is the
///          one type the standard lets a handler touch.
volatile std::sig_atomic_t g_stopSignalNumber = 0;

po::options_description createOptionsDescription() {
  po::options_description desc("Allowed options");
  desc.add_options()
    ("help", "produce help message")
    ("ls_ip_addr", po::value<std::string>(), "ip address to use for layout service socket")
    ("ls_port", po::value<int>(), "port to use for layout service socket")
    ("ls_min_tp_size", po::value<int>(), "min size of grpc layout service thread pool")
    ("ls_max_tp_size", po::value<int>(), "max size of grpc layout service thread pool")
    ("console_logging_level", po::value<std::string>(), "severity logging level on std output")
    ("file_logging_level", po::value<std::string>(), "severity logging level in file")
    ("max_colouring_depth", po::value<std::string>(), "max depth in the colouring stage, default is 1, inputting the word MAX will result in no depth limit");

  return desc;  
}


/// @brief Reports the first required option the command line left out.
bool checkIfRequiredParamMissing(const po::variables_map& vm) {
  constexpr std::array<std::pair<const char*, const char*>, 6> requiredParams{{
    {"ls_ip_addr", "Layout service ip address"},
    {"ls_port", "Layout service port"},
    {"ls_min_tp_size", "Min size of grpc layout service pool"},
    {"ls_max_tp_size", "Max size of grpc layout service pool"},
    {"console_logging_level", "Console logging level"},
    {"file_logging_level", "File logging level"},
  }};

  for (const auto& [optionName, descriptionForError] : requiredParams) {
    if (vm.count(optionName) == 1) continue;
    std::cerr << descriptionForError << " not specified\n";
    return true;
  }
  return false;
}


/// @brief Records which signal asked the service to stop, and nothing else.
/// @details Neither logging nor grpc::Server::Shutdown may be called from a signal
///          handler: both allocate and take locks, and a signal arriving while the
///          main thread holds the log mutex would deadlock. The main loop sees this
///          flag, logs the signal and shuts the server down itself.
void requestServiceStop(int signalNumber) {
  g_stopSignalNumber = signalNumber;
}


int main(int argc, char** argv) {
  const auto desc = createOptionsDescription();
  po::variables_map vm;
  try {
    po::store(po::parse_command_line(argc, argv, desc), vm);
    po::notify(vm);
  } catch (const std::exception& error) {
    // Without this an unknown or malformed option left main through std::terminate.
    std::cerr << "Could not read the command line: " << error.what() << "\n";
    return 1;
  }

  if (vm.count("help")) {
    std::cout << desc << "\n";
    return 0;
  }

  if (checkIfRequiredParamMissing(vm)) return 1;

  const auto layoutServiceIpAddress = vm["ls_ip_addr"].as<std::string>();
  const auto layoutServicePort = vm["ls_port"].as<int>();
  const auto minPollersOption = vm["ls_min_tp_size"].as<int>();
  const auto maxPollersOption = vm["ls_max_tp_size"].as<int>();

  // Read as int and used as sizes, so a negative one would turn into a huge count.
  if (minPollersOption < 0 || maxPollersOption < 0) {
    std::cerr << "Invalid values for thread pool size specification: neither may be negative\n";
    return 1;
  }
  if (minPollersOption > maxPollersOption) {
    std::cerr << "Invalid values for thread pool size specification: min cannot be greater than max\n";
    return 1;
  }
  const auto minLayoutServiceThreadPoolSize = static_cast<size_t>(minPollersOption);
  const auto maxLayoutServiceThreadPoolSize = static_cast<size_t>(maxPollersOption);

  uint32_t maxColouringDepth = 1;
  if (vm.count("max_colouring_depth") != 0) {
    const auto maxColouringDepthStr = vm["max_colouring_depth"].as<std::string>();
    try {
      maxColouringDepth = (maxColouringDepthStr == "MAX")
        ? std::numeric_limits<uint32_t>::max()
        : static_cast<uint32_t>(std::stoi(maxColouringDepthStr));
    } catch (const std::exception&) {
      std::cerr << "Invalid value for max_colouring_depth: " << maxColouringDepthStr
        << " is neither MAX nor a number\n";
      return 1;
    }
  }

  logging::initLogging(
    "/app/old_log_data/",
    logging::convertStrToTrivialSeverity(vm["console_logging_level"].as<std::string>()), 
    logging::convertStrToTrivialSeverity(vm["file_logging_level"].as<std::string>())
  );

  logging::log_info(
    "Starting grpc server on " + layoutServiceIpAddress + ":"
    + std::to_string(layoutServicePort) + "..." 
  );

  std::signal(SIGTSTP, requestServiceStop);
  std::signal(SIGINT, requestServiceStop);

  GrpcLayoutService grpcLayoutService(
    createDefaultGraphColourerAlgParams(), 
    createDefaultLayoutDrawerAlgParams(), 
    maxColouringDepth,
    2.0
  );
  grpc::ServerBuilder builder;
  builder.AddListeningPort(
    layoutServiceIpAddress + ":" + std::to_string(layoutServicePort), 
    grpc::InsecureServerCredentials()
  );
  builder.SetSyncServerOption(
    grpc::ServerBuilder::SyncServerOption::NUM_CQS, 1
  );
  if (minLayoutServiceThreadPoolSize > 0) {
    builder.SetSyncServerOption(
        grpc::ServerBuilder::SyncServerOption::MIN_POLLERS, minLayoutServiceThreadPoolSize
    );
  }
  if (maxLayoutServiceThreadPoolSize > 0) {
    builder.SetSyncServerOption(
        grpc::ServerBuilder::SyncServerOption::MAX_POLLERS, maxLayoutServiceThreadPoolSize
    );
  }
  builder.RegisterService(&grpcLayoutService);
  std::unique_ptr<grpc::Server> grpcServer(builder.BuildAndStart());
  logging::log_info(
    "Started grpc server on " + layoutServiceIpAddress + ":"
    + std::to_string(layoutServicePort) + "." 
  );
  std::thread grpcServerThread([&grpcServer]() -> void {
    grpcServer->Wait();
  });
  
  while (g_stopSignalNumber == 0) {
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
  }

  // Logged here rather than in the handler, which may not log at all.
  logging::log_info(
    "Received signal " + std::to_string(g_stopSignalNumber)
    + ", will attempt to close the service..."
  );
  logging::log_info(
    "Shutting down grpc server on " + layoutServiceIpAddress + ":"
    + std::to_string(layoutServicePort) + "..." 
  );

  grpcServer->Shutdown();
  grpcServerThread.join();

  logging::log_info(
    "Shut down grpc server on " + layoutServiceIpAddress + ":"
    + std::to_string(layoutServicePort) + "." 
  );

  return 0;
}
