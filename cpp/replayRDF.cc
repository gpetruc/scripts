#include <ROOT/RDataFrame.hxx>
#include <ROOT/RDF/HistoModels.hxx>
#include <ROOT/RDF/RInterface.hxx>
#include <ROOT/RDF/RLoopManager.hxx>
#include <ROOT/RDFHelpers.hxx>
#include <ROOT/TThreadExecutor.hxx>
#include <ROOT/RLogger.hxx>
#include <ROOT/TSeq.hxx>
#include <ROOT/TThreadExecutor.hxx>
#include <TH1.h>
#include <TH2.h>
#include <TH3.h>
#include <TStopwatch.h>
#include <TSystem.h>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <numeric>
#include <string>
#include <thread>
#include <vector>
#include <filesystem>
#include <nlohmann/json.hpp>

#include <getopt.h>

namespace fs = std::filesystem;

using HistResult = ROOT::RDF::RResultPtr<ROOT::Experimental::RHist<ROOT::Experimental::RBinWithError>>;
using HistMap = ROOT::RDF::Experimental::RResultMap<ROOT::Experimental::RHist<ROOT::Experimental::RBinWithError>>;
using HistResultU = ROOT::RDF::RResultPtr<ROOT::Experimental::RHist<double>>;
using HistMapU = ROOT::RDF::Experimental::RResultMap<ROOT::Experimental::RHist<double>>;

struct AllFutures {
  std::vector<HistResult> hist;
  std::vector<HistMap> histVars;
  std::vector<HistResultU> histU;
  std::vector<HistMapU> histVarsU;
  std::vector<ROOT::RDF::RResultPtr<::TH1D>> histo1D;
  std::vector<ROOT::RDF::RResultPtr<::TH2D>> histo2D;
  std::vector<ROOT::RDF::RResultPtr<::TH3D>> histo3D;
  std::vector<ROOT::RDF::Experimental::RResultMap<::TH1D>> histoVars1D;
  std::vector<ROOT::RDF::Experimental::RResultMap<::TH2D>> histoVars2D;
  std::vector<ROOT::RDF::Experimental::RResultMap<::TH3D>> histoVars3D;
  std::vector<ROOT::RDF::RResultPtr<double>> sums;
  std::vector<ROOT::RDF::Experimental::RResultMap<double>> sumsVars;
  std::vector<ROOT::RDF::RResultHandle> others;
  unsigned int size() const {
    return hist.size() + histU.size() + histo1D.size() + histo2D.size() + histo3D.size() + sums.size() + others.size();
  }
  void bookVariations() {
    for (const auto& plot : hist)
      histVars.push_back(ROOT::RDF::Experimental::VariationsFor(plot));
    for (const auto& plot : histU)
      histVarsU.push_back(ROOT::RDF::Experimental::VariationsFor(plot));
    for (const auto& plot : histo1D)
      histoVars1D.push_back(ROOT::RDF::Experimental::VariationsFor(plot));
    for (const auto& plot : histo2D)
      histoVars2D.push_back(ROOT::RDF::Experimental::VariationsFor(plot));
    for (const auto& plot : histo3D)
      histoVars3D.push_back(ROOT::RDF::Experimental::VariationsFor(plot));
    for (const auto& sum : sums)
      sumsVars.push_back(ROOT::RDF::Experimental::VariationsFor(sum));
  }
};

std::string dt(const std::chrono::high_resolution_clock::time_point& t2,
               const std::chrono::high_resolution_clock::time_point& t1) {
  unsigned int ms = std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1).count();
  return std::to_string(ms) + " ms";
}

std::string execAndCapture(const std::string& cmd) {
  std::array<char, 4096> buffer;
  std::string result;

  std::unique_ptr<FILE, decltype(&pclose)> pipe(popen(cmd.c_str(), "r"), pclose);
  if (!pipe)
    throw std::runtime_error("popen() failed for " + cmd);
  while (fgets(buffer.data(), buffer.size(), pipe.get()))
    result += buffer.data();
  if (pclose(pipe.release()) == -1) {
    throw std::runtime_error("Command failed on pclose " + cmd);
  }
  while (!result.empty() && (result.back() == '\n' || result.back() == '\r')) {
    result.pop_back();
  }
  return result;
}

FILE* perfFifoFile = nullptr;
void perf_start(const std::string& perfFifo) {
  if (!perfFifo.empty()) {
    if (!perfFifoFile) {
      printf("Using FIFO %s for controlling PERF...\n", perfFifo.c_str());
      perfFifoFile = fopen(perfFifo.c_str(), "w");
      if (!perfFifoFile) {
        std::cerr << "Error: could not open FIFO " << perfFifo << " for writing: " << strerror(errno) << std::endl;
        abort();
      }
    }
    fprintf(perfFifoFile, "enable\n");
    fflush(perfFifoFile);
  }
}
void perf_stop(const std::string& perfFifo) {
  if (!perfFifo.empty() && perfFifoFile) {
    fprintf(perfFifoFile, "disable\n");
    fflush(perfFifoFile);
  }
}

ROOT::RDF::RNode createDF(const nlohmann::json& json,
                          std::unique_ptr<ROOT::RDataFrame>& df,
                          const std::string& sourceName) {
  auto fileNames = json.at("files").get<std::vector<std::string>>();
  df = std::make_unique<ROOT::RDataFrame>(json.at("treeName").get<std::string>(), fileNames);
  if (!json.at("friends").get<std::vector<std::string>>().empty()) {
    throw std::runtime_error("Friend trees for " + sourceName + " are not supported in this version of replayRDF");
  }
  ROOT::RDF::RNode ret = ROOT::RDF::AsRNode(*df);
  for (const auto& [metaName, metaValue] : json.at("meta").items()) {
    if (metaValue.is_string()) {
      ret = ret.Define(metaName, metaValue.get<std::string>());
    } else if (metaValue.is_number_float()) {
      double val = metaValue.get<double>();
      ret = ret.DefinePerSample(metaName, [val](unsigned int slot, const ROOT::RDF::RSampleInfo& id) { return val; });
    } else {
      throw std::runtime_error("Unsupported metadata type for " + metaName + " in " + sourceName);
    }
  }
  return ret;
}

void buildFutures(const nlohmann::json& json,
                  ROOT::RDF::RNode root,
                  AllFutures& futures,
                  const std::string& sourceName,
                  bool verbose = false) {
  for (const auto& future : json.at("futures")) {
    const auto& type = future.at("type").get_ref<const std::string&>();
    if (type == "Hist") {
      std::vector<ROOT::Experimental::RAxisVariant> axes;
      for (const auto& axis : future.at("model")) {
        const auto& axisType = axis.at("type").get_ref<const std::string&>();
        if (axisType == "RRegularAxis") {
          unsigned int nBins = axis.at("nbins").get<int>();
          double xMin = axis.at("low").get<double>();
          double xMax = axis.at("high").get<double>();
          bool overflow = axis.at("overflows").get<bool>();
          axes.push_back(ROOT::Experimental::RRegularAxis{nBins, {xMin, xMax}, overflow});
        } else if (axisType == "RVariableBinAxis") {
          unsigned int nBins = axis.at("nbins").get<int>();
          std::vector<double> edges = axis.at("bins").get<std::vector<double>>();
          bool overflow = axis.at("overflows").get<bool>();
          assert(edges.size() == nBins + 1);
          axes.push_back(ROOT::Experimental::RVariableBinAxis{edges, overflow});
        } else {
          throw std::runtime_error("Unsupported axis type: " + axisType + " in " + sourceName);
        }
      }
      auto columns = future.at("columns").get<std::vector<std::string>>();
      auto weight = future.at("args").get<std::vector<std::string>>();
      if (weight.size() == 1) {
        futures.hist.push_back(root.Hist(axes, columns, weight.front()));
      } else if (weight.empty()) {
        futures.histU.push_back(root.Hist(axes, columns));
      } else
        throw std::runtime_error("Unsupported weight size: " + std::to_string(weight.size()) + " in " + sourceName);
    } else if (type == "Histo1D") {
      auto columns = future.at("columns").get<std::vector<std::string>>();
      const auto& model = future.at("model");
      const auto name = model.at("name").get_ref<const std::string&>().c_str();
      const auto title = model.at("title").get_ref<const std::string&>().c_str();
      ROOT::RDF::TH1DModel model1d;
      if (model.contains("binsX")) {
        std::vector<double> edges = model["binsX"].get<std::vector<double>>();
        model1d = ROOT::RDF::TH1DModel(name, title, edges.size() - 1, edges.data());
      } else {
        model1d = ROOT::RDF::TH1DModel(
            name, title, model.at("nbinsX").get<int>(), model.at("lowX").get<double>(), model.at("highX").get<double>());
      }
      if (columns.size() == 1) {
        futures.histo1D.push_back(root.Histo1D(model1d, columns[0]));
      } else if (columns.size() == 2) {
        futures.histo1D.push_back(root.Histo1D(model1d, columns[0], columns[1]));
      } else {
        throw std::runtime_error("Unsupported " + type + " : " + name + " with " + std::to_string(columns.size()) +
                                 " columns in " + sourceName);
      }
    } else if (type == "Histo2D") {
      auto columns = future.at("columns").get<std::vector<std::string>>();
      const auto& model = future.at("model");
      const auto name = model.at("name").get_ref<const std::string&>().c_str();
      const auto title = model.at("title").get_ref<const std::string&>().c_str();
      ROOT::RDF::TH2DModel model2d;
      if (model.contains("binsX")) {
        std::vector<double> edgesX = model["binsX"].get<std::vector<double>>();
        if (model.contains("binsY")) {
          std::vector<double> edgesY = model["binsY"].get<std::vector<double>>();
          model2d =
              ROOT::RDF::TH2DModel(name, title, edgesX.size() - 1, edgesX.data(), edgesY.size() - 1, edgesY.data());
        } else {
          model2d = ROOT::RDF::TH2DModel(name,
                                         title,
                                         edgesX.size() - 1,
                                         edgesX.data(),
                                         model.at("nbinsY").get<int>(),
                                         model.at("lowY").get<double>(),
                                         model.at("highY").get<double>());
        }
      } else {
        if (model.contains("binsY")) {
          std::vector<double> edgesY = model["binsY"].get<std::vector<double>>();
          model2d = ROOT::RDF::TH2DModel(name,
                                         title,
                                         model.at("nbinsX").get<int>(),
                                         model.at("lowX").get<double>(),
                                         model.at("highX").get<double>(),
                                         edgesY.size() - 1,
                                         edgesY.data());
        } else {
          model2d = ROOT::RDF::TH2DModel(name,
                                         title,
                                         model.at("nbinsX").get<int>(),
                                         model.at("lowX").get<double>(),
                                         model.at("highX").get<double>(),
                                         model.at("nbinsY").get<int>(),
                                         model.at("lowY").get<double>(),
                                         model.at("highY").get<double>());
        }
      }
      if (columns.size() == 2) {
        futures.histo2D.push_back(root.Histo2D(model2d, columns[0], columns[1]));
      } else if (columns.size() == 3) {
        futures.histo2D.push_back(root.Histo2D(model2d, columns[0], columns[1], columns[2]));
      } else {
        throw std::runtime_error("Unsupported " + type + " : " + name + " with " + std::to_string(columns.size()) +
                                 " columns in " + sourceName);
      }
    } else if (type == "Histo3D") {
      auto columns = future.at("columns").get<std::vector<std::string>>();
      const auto& model = future.at("model");
      const auto name = model.at("name").get_ref<const std::string&>().c_str();
      const auto title = model.at("title").get_ref<const std::string&>().c_str();
      ROOT::RDF::TH3DModel model3d;
      if (model.contains("binsX")) {
        std::vector<double> edgesX = model["binsX"].get<std::vector<double>>();
        std::vector<double> edgesY = model.at("binsY").get<std::vector<double>>();
        std::vector<double> edgesZ = model.at("binsZ").get<std::vector<double>>();
        model3d = ROOT::RDF::TH3DModel(name,
                                       title,
                                       edgesX.size() - 1,
                                       edgesX.data(),
                                       edgesY.size() - 1,
                                       edgesY.data(),
                                       edgesZ.size() - 1,
                                       edgesZ.data());
      } else {
        model3d = ROOT::RDF::TH3DModel(name,
                                       title,
                                       model.at("nbinsX").get<int>(),
                                       model.at("lowX").get<double>(),
                                       model.at("highX").get<double>(),
                                       model.at("nbinsY").get<int>(),
                                       model.at("lowY").get<double>(),
                                       model.at("highY").get<double>(),
                                       model.at("nbinsY").get<int>(),
                                       model.at("lowY").get<double>(),
                                       model.at("highY").get<double>());
      }
      if (columns.size() == 3) {
        futures.histo3D.push_back(root.Histo3D(model3d, columns[0], columns[1], columns[2]));
      } else if (columns.size() == 4) {
        futures.histo3D.push_back(root.Histo3D(model3d, columns[0], columns[1], columns[2], columns[3]));
      } else {
        throw std::runtime_error("Unsupported " + type + " : " + name + " with " + std::to_string(columns.size()) +
                                 " columns in " + sourceName);
      }
    } else if (type == "Sum") {
      futures.sums.push_back(root.Sum(future.at("name").get_ref<const std::string&>().c_str()));
    } else {
      std::cerr << "Skipping unsupported future type: " << type << " in " << sourceName << std::endl;
    }
  }
}

void buildGraph(const nlohmann::json& rootJson,
                ROOT::RDF::RNode root,
                std::vector<ROOT::RDF::RNode>& nodes,
                AllFutures& futures,
                const std::string& sourceName,
                bool verbose = false) {
  std::vector<std::pair<const nlohmann::json*, ROOT::RDF::RNode>> stack;
  stack.emplace_back(&rootJson, root);
  while (!stack.empty()) {
    auto [jsonPtr, rdf] = stack.back();
    stack.pop_back();
    buildFutures(*jsonPtr, rdf, futures, sourceName, verbose);
    for (const auto& node : jsonPtr->at("branches")) {
      const auto& op = node.at("type").get_ref<const std::string&>();
      if (op == "Define") {
        const auto& colName = node.at("name").get_ref<const std::string&>();
        const auto& expr = node.at("expr").get_ref<const std::string&>();
        if (verbose)
          std::cout << "Defining column: " << colName << " with expression: " << expr << std::endl;
        nodes.emplace_back(rdf.Define(colName, expr));
      } else if (op == "Redefine") {
        const auto& colName = node.at("name").get_ref<const std::string&>();
        const auto& expr = node.at("expr").get_ref<const std::string&>();
        if (verbose)
          std::cout << "Redefining column: " << colName << " with expression: " << expr << std::endl;
        nodes.emplace_back(rdf.Redefine(colName, expr));
      } else if (op == "Alias") {
        const auto& colName = node.at("name").get_ref<const std::string&>();
        const auto& expr = node.at("expr").get_ref<const std::string&>();
        if (verbose)
          std::cout << "Aliasing column: " << colName << " from " << expr << std::endl;
        nodes.emplace_back(rdf.Alias(colName, expr));
      } else if (op == "Filter") {
        const auto& expr = node.at("expr").get_ref<const std::string&>();
        if (node.contains("name")) {
          const auto& name = node.at("name").get_ref<const std::string&>();
          if (verbose)
            std::cout << "Filtering with expression: " << expr << " and name: " << name << std::endl;
          nodes.emplace_back(rdf.Filter(expr, name));
        } else {
          if (verbose)
            std::cout << "Filtering with expression: " << expr << std::endl;
          nodes.emplace_back(rdf.Filter(expr));
        }
      } else if (op == "Vary") {
        const auto& name = node.at("name").get_ref<const std::string&>();
        const auto& expr = node.at("expr").get_ref<const std::string&>();
        const auto& variationName = node.at("variationName").get_ref<const std::string&>();
        auto variationTags = node.at("variationTags").get<std::vector<std::string>>();
        if (verbose)
          std::cout << "Varying " << variationName << " with expression: " << expr << " and name: " << name
                    << std::endl;
        nodes.emplace_back(rdf.Vary(name, expr, variationTags, variationName));
      } else {
        throw std::runtime_error("Unsupported operation: " + op + " in " + sourceName);
      }
      stack.emplace_back(&node, nodes.back());
    }
  }
}

bool maybeCorrectionlib(int verbose = 0) {
  try {
    std::string corrInc = execAndCapture("correction config --incdir");
    if (verbose > 0) {
      std::cout << "Detected correctionlib include directory: " << corrInc << std::endl;
    }
    std::string corrLib = execAndCapture("correction config --libdir");
    gInterpreter->AddIncludePath(corrInc.c_str());
    gSystem->AddDynamicPath(corrLib.c_str());
    gInterpreter->Declare("#include <correction.h>");
    gSystem->Load("libcorrectionlib.so");
    return true;
  } catch (const std::exception& e) {
    if (verbose > 0) {
      std::cout << "No correctionlib detected" << std::endl;
    }
  }
  return false;
}

bool maybeCMSJMECalculators(int verbose = 0) {
  try {
    std::string cmsJMECalc = execAndCapture(
        "python3 -c 'import importlib.resources; print(importlib.resources.files(\"CMSJMECalculators\"))'");
    if (verbose > 0) {
      std::cout << "Detected CMSJMECalculators directory: " << cmsJMECalc << std::endl;
    }
    gInterpreter->AddIncludePath((cmsJMECalc + "/include").c_str());
    gSystem->AddDynamicPath((cmsJMECalc + "/lib").c_str());
    fs::path jmeInc = fs::path(cmsJMECalc) / "include";
    for (const auto& entry : fs::directory_iterator(jmeInc)) {
      if (entry.is_regular_file()) {
        auto filename = entry.path().filename().string();
        if (verbose > 1) {
          std::cout << "Adding include file: " << filename << std::endl;
        }
        gInterpreter->Declare(("#include <" + filename + ">").c_str());
      }
    }
    gSystem->Load("libCMSJMECalculators.so");
    return true;
  } catch (const std::exception& e) {
    if (verbose > 0) {
      std::cout << "No CMSJMECalculators detected" << std::endl;
    }
  }
  return false;
}

void init(const nlohmann::json& inits, bool mergeDeclares, int verbose) {
  auto t0 = std::chrono::high_resolution_clock::now();
  // Gather all include paths
  std::set<std::string> includePaths;
  for (const auto& [headerName, headerInfo] : inits.at("headers").items()) {
    for (const auto& includePath : headerInfo.at("includePaths")) {
      includePaths.insert(gSystem->ExpandPathName(includePath.get_ref<const std::string&>().c_str()));
    }
  }
  // Gather all library paths
  std::set<std::string> libraryPaths, libs;
  for (const auto& [libName, libInfo] : inits.at("libraries").items()) {
    fs::path libPath = gSystem->ExpandPathName(libInfo.at("path").get_ref<const std::string&>().c_str());
    if (!fs::exists(libPath)) {
      throw std::runtime_error("Library path does not exist: " + libPath.string());
    }
    libraryPaths.insert(libPath.parent_path().string());
    libs.insert(libPath.filename().string());
  }
  // Pass info to the interpreter
  for (const auto& ip : includePaths) {
    if (verbose > 1)
      std::cout << "Adding include path: " << ip << std::endl;
    gInterpreter->AddIncludePath(ip.c_str());
  }
  for (const auto& lp : libraryPaths) {
    if (verbose > 1)
      std::cout << "Adding library path: " << lp << std::endl;
    gSystem->AddDynamicPath(lp.c_str());
  }
  auto t0p2 = std::chrono::high_resolution_clock::now();
  bool withCorrLib = maybeCorrectionlib(verbose + 1);
  bool withCMSJMECalculators = maybeCMSJMECalculators(verbose + 1);
  auto t0p3 = std::chrono::high_resolution_clock::now();
  if (verbose > 0)
    std::cout << "Initialization of correctionlib and CMSJMECalculators): " << dt(t0p3, t0p2) << std::endl;
  for (const auto& lib : libs) {
    if (verbose > 1)
      std::cout << "Loading library: " << lib << std::endl;
    gSystem->Load(lib.c_str());
  }
  auto t0p4 = std::chrono::high_resolution_clock::now();
  // Process code lines from initilizations
  unsigned int nblocks = 0, nlines = 0, nincludes = 0;
  std::stringstream ss;
  for (const auto& cl : inits.at("codelines")) {
    const auto& op = cl["op"].get_ref<const std::string&>();
    const auto& code = cl["code"].get_ref<const std::string&>();
    nblocks++;
    nlines += std::count(code.begin(), code.end(), '\n');
    if (verbose > 2)
      std::cout << "Executing " << op << " code: " << code << std::endl;
    bool ok = true;
    if (op == "Declare") {
      if (code.compare(0, 8, "#include") == 0) {
        nincludes++;
        ok = gInterpreter->Declare(code.c_str());
      } else if (mergeDeclares) {
        ss << code << "\n";
      } else {
        ok = gInterpreter->Declare(code.c_str());
      }
    } else if (op == "ProcessLine") {
      gInterpreter->ProcessLine(code.c_str());
    } else {
      throw std::runtime_error("Unsupported operation: " + op + " in initialization code");
    }
    if (!ok) {
      throw std::runtime_error("Error executing " + op + " code: " + code + " in initialization code");
    }
  }
  if (mergeDeclares)
    gInterpreter->Declare(ss.str().c_str());
  auto t1 = std::chrono::high_resolution_clock::now();
  std::cout << "Initialization time: " << dt(t1, t0) << " (" << includePaths.size() << " include paths, "
            << libraryPaths.size() << " library paths, " << libs.size() << " libraries, "
            << (withCorrLib ? " correctionlib, " : "") << (withCMSJMECalculators ? " CMSJMECalculators, " : "")
            << nincludes << " includes, " << nblocks << " code blocks, " << nlines
            << (mergeDeclares ? " merged lines" : "lines") << ")" << std::endl;
}

void doSource(const nlohmann::json& source,
              std::unique_ptr<ROOT::RDataFrame>& df,
              std::vector<ROOT::RDF::RNode>& nodes,
              AllFutures& futures,
              bool systematics,
              int verbose) {
  auto sourceName = source.at("source").get<std::string>();
  auto t0 = std::chrono::high_resolution_clock::now();
  auto rdf = createDF(source, df, sourceName);
  auto t1 = std::chrono::high_resolution_clock::now();
  if (verbose)
    std::cout << "Created RDataFrame for source: " + sourceName + " in " + dt(t1, t0) << std::endl;
  buildGraph(source, rdf, nodes, futures, sourceName, verbose > 1);
  auto t2 = std::chrono::high_resolution_clock::now();
  if (verbose)
    std::cout << "Built graphs for source: " + sourceName + " in " + dt(t2, t1) << std::endl;
  if (systematics) {
    futures.bookVariations();
    auto t3 = std::chrono::high_resolution_clock::now();
    if (verbose)
      std::cout << "Built variations for source: " + sourceName + " in " + dt(t3, t2) << std::endl;
  }
}

int main(int argc, char** argv) {
  unsigned int nThreads = 0, nSamples = -1, verbose = 0, rdfVerbosity = 0;
  std::vector<ROOT::ELogLevel> verbosityLevels{
      ROOT::ELogLevel::kWarning, ROOT::ELogLevel::kInfo, ROOT::ELogLevel::kDebug, ROOT::ELogLevel::kDebug + 20};
  std::string perfFifo;
  bool systematics = false, run = false, bookAndRun = false, parallel = false, mergeDeclares = false,
       postponeVary = false;
  for (;;) {
    int this_option_optind = optind ? optind : 1;
    int option_index = 0;
    static struct option long_options[] = {{"samples", required_argument, nullptr, 'n'},
                                           {"threads", required_argument, nullptr, 'j'},
                                           {"syst", no_argument, nullptr, 'S'},
                                           {"run", no_argument, nullptr, 'r'},
                                           {"book-and-run", no_argument, nullptr, 'R'},
                                           {"verbose", no_argument, nullptr, 'v'},
                                           {"rdfVerbose", no_argument, nullptr, 'V'},
                                           {"perf-fifo", required_argument, nullptr, 'P'},
                                           {"help", no_argument, nullptr, 'h'},
                                           {"parallel", no_argument, nullptr, 'J'},
                                           {"postpone-vary", no_argument, nullptr, 'p'},
                                           {"merge-declares", no_argument, nullptr, 'M'},
                                           {nullptr, 0, nullptr, 0}};

    int optc = getopt_long(argc, argv, "n:j:P:SvVhrJMpR", long_options, &option_index);
    if (optc == -1)
      break;

    switch (optc) {
      case 'n':
        nSamples = std::stoi(optarg);
        break;
      case 'j':
        nThreads = std::stoi(optarg);
        break;
      case 'P':
        perfFifo = optarg;
        break;
      case 'J':
        parallel = true;
        break;
      case 'M':
        mergeDeclares = true;
        break;
      case 'p':
        postponeVary = true;
        break;
      case 'S':
        systematics = true;
        break;
      case 'R':
        bookAndRun = true;
        break;
      case 'r':
        run = true;
        break;
      case 'v':
        verbose++;
        break;
      case 'V':
        if (rdfVerbosity < verbosityLevels.size() - 1) {
          rdfVerbosity++;
        } else {
          std::cerr << "Warning: verbosity level " << rdfVerbosity + 1 << " is not supported, using maximum level "
                    << verbosityLevels.size() - 1 << std::endl;
        }
        break;
      case 'h':
      default:
        std::cout << "Usage: " << argv[0] << " json [-n nSamples] [-j nThreads] [--syst] [-v[v]] [-V[V[V]]]"
                  << std::endl;
        return (optc == 'h') ? 0 : 1;
    }
  }
  if (nThreads == 0) {
    ROOT::EnableThreadSafety();
  } else {
    ROOT::EnableImplicitMT(nThreads);
  }
  FILE* f = fopen(argv[optind], "r");
  auto json = nlohmann::json::parse(f, nullptr, false);
  fclose(f);
  unsigned int nSources = json["sources"].size();
  std::cout << "Parsed JSON: " << argv[optind] << ", version: " << json["version"].get<int>()
            << ", sources: " << nSources << std::endl;
  auto tZ = std::chrono::high_resolution_clock::now();
  // initialization
  init(json["initializations"], mergeDeclares, verbose);
  // process sources
  nSamples = (nSamples == 0) ? nSources : std::min(nSamples, nSources);
  std::vector<std::unique_ptr<ROOT::RDataFrame>> allDfs(nSamples);
  std::vector<std::vector<ROOT::RDF::RNode>> allNodes(nSamples);
  std::vector<AllFutures> allFutures(nSamples);
  std::vector<ROOT::RDF::RResultHandle> allCounts;
  std::vector<ULong64_t> completedCounts(nSamples, 0);
  perf_start(perfFifo);
  if (nThreads == 0 || !(parallel || bookAndRun)) {
    auto t0 = std::chrono::high_resolution_clock::now();
    unsigned int iSample = 0;
    for (const auto& source : json["sources"]) {
      auto& df = allDfs[iSample];
      doSource(source, df, allNodes[iSample], allFutures[iSample], systematics && !postponeVary, verbose);
      if (bookAndRun) {
        allCounts.push_back(df->Count());
        completedCounts[iSample] = allCounts.back().GetValue<ULong64_t>();  // triggers the run
      }
      if ((++iSample) >= nSamples)
        break;
    }
    if (systematics && postponeVary) {
      auto t1a = std::chrono::high_resolution_clock::now();
      for (unsigned int iSample = 0; iSample < nSamples; ++iSample) {
        allFutures[iSample].bookVariations();
      }
      auto t1b = std::chrono::high_resolution_clock::now();
      std::cout << "Booked variations for " << nSamples << " sources in " << dt(t1b, t1a) << std::endl;
    }
    auto t1 = std::chrono::high_resolution_clock::now();
    std::cout << "Serially booked " << nSamples << " sources "
              << (systematics ? "with systematics" : "without systematics") << " in " << dt(t1, t0) << ", "
              << dt(t1, tZ) << " including initialization." << std::endl;
  } else if (bookAndRun) {
    TStopwatch sw;
    sw.Start();
    auto t0 = std::chrono::high_resolution_clock::now();
    std::vector<std::thread> threads;
    std::vector<unsigned long> tstart(nSamples, 0);
    for (unsigned int iSample = 0; iSample < nSamples; ++iSample) {
      auto& source = json["sources"][iSample];
#if 0      
      threads.emplace_back([&, iSample]() {
        doSource(source, allDfs[iSample], allNodes[iSample], allFutures[iSample], systematics, verbose);
        // trigger a JIT
        ROOT::Detail::RDF::RLoopManager().Jit();
        // record start t
        unsigned long tmillis =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - tZ)
                .count();
        tstart[iSample] = tmillis;
        completedCounts[iSample] = allDfs[iSample]->Count().GetValue();  // triggers the run
      });
#else
      doSource(source, allDfs[iSample], allNodes[iSample], allFutures[iSample], systematics, verbose);
      // trigger a JIT
      ROOT::Detail::RDF::RLoopManager().Jit();
      // record start t
      unsigned long tmillis =
          std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - tZ).count();
      tstart[iSample] = tmillis;
      threads.emplace_back([&, iSample]() {
        completedCounts[iSample] = allDfs[iSample]->Count().GetValue();  // triggers the run
      });
      ;
#endif
    }
    for (auto& t : threads) {
      t.join();
    }
    sw.Stop();
    auto t1 = std::chrono::high_resolution_clock::now();
    float cpu = sw.CpuTime() / (std::max(0.001, sw.RealTime()));
    auto tfirst = std::min_element(tstart.begin(), tstart.end()),
         tlast = std::max_element(tstart.begin(), tstart.end());
    std::cout << "Parallely booked " << nSamples << " sources "
              << (systematics ? "with systematics" : "without systematics") << " in " << dt(t1, t0) << ", "
              << dt(t1, tZ) << " including initialization. CPU: " << cpu << " " << std::endl;
    std::cout << "First source started at " << *tfirst << " ms, last source started at " << *tlast << " ms "
              << std::endl;
  } else {
    auto t0 = std::chrono::high_resolution_clock::now();
    ROOT::TThreadExecutor pool;
    pool.Foreach(
        [&](unsigned int iSample) {
          auto& source = json["sources"][iSample];
          doSource(
              source, allDfs[iSample], allNodes[iSample], allFutures[iSample], systematics && !postponeVary, verbose);
        },
        ROOT::TSeqU(nSamples));
    if (systematics && postponeVary) {
      auto t1a = std::chrono::high_resolution_clock::now();
      pool.Foreach([&](unsigned int iSample) { allFutures[iSample].bookVariations(); }, ROOT::TSeqU(nSamples));
      auto t1b = std::chrono::high_resolution_clock::now();
      std::cout << "Booked variations for " << nSamples << " sources in " << dt(t1b, t1a) << std::endl;
    }
    auto t1 = std::chrono::high_resolution_clock::now();
    std::cout << "Parallely booked " << nSamples << " sources "
              << (systematics ? "with systematics" : "without systematics") << " in " << dt(t1, t0) << ", "
              << dt(t1, tZ) << " including initialization." << std::endl;
  }
  perf_stop(perfFifo);
  unsigned int nNodes = 0, nFutures = 0;
  for (unsigned int iSample = 0; iSample < nSamples; ++iSample) {
    nNodes += allNodes[iSample].size();
    nFutures += allFutures[iSample].size();
  }
  std::cout << "Total nodes: " << nNodes << ", total futures: " << nFutures << std::endl;
  if (run) {
    auto t1 = std::chrono::high_resolution_clock::now();
    for (auto& df : allDfs)
      allCounts.push_back(df->Count());
    auto t2 = std::chrono::high_resolution_clock::now();
    std::cout << "Serially booked counts for " << nSamples << " sources in " << dt(t2, t1) << std::endl;
    assert(allCounts.size() == nSamples);
    std::cout << "Executing graphs for " << nSamples << " sources with " << nThreads << " threads" << std::endl;
    auto t3 = std::chrono::high_resolution_clock::now();
    ROOT::Detail::RDF::RLoopManager().Jit();
    TStopwatch sw;
    sw.Start();
    auto tj = std::chrono::high_resolution_clock::now();
    ROOT::RDF::RunGraphs(allCounts);
    auto t4 = std::chrono::high_resolution_clock::now();
    sw.Stop();
    float cpu = sw.CpuTime() / (std::max(0.001, sw.RealTime()));
    unsigned long count = 0;
    for (auto& c : allCounts) {
      count += c.GetValue<ULong64_t>();
    }
    std::cout << "Executed " << nSamples << " sources with a total of " << count << " events in " << dt(t4, t3)
              << "(JIT " << dt(tj, t3) << ", noJIT " << dt(t4, tj) << ", CPU: " << cpu << " )" << std::endl;
  }
  return 0;
}