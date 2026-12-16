#include <atomic>
#include <condition_variable>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <mutex>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

#include <ROOT/RDataFrame.hxx>
#include <ROOT/RDF/HistoModels.hxx>
#include <ROOT/RDF/RInterface.hxx>
#include <ROOT/RDFHelpers.hxx>
#include <ROOT/RVec.hxx>
#include <ROOT/RLogger.hxx>
#include <ROOT/TSeq.hxx>
#include <ROOT/TThreadExecutor.hxx>
#include <Math/GenVector/LorentzVector.h>
#include <Math/GenVector/PtEtaPhiM4D.h>
#include <Math/Vector4D.h>
#include <TInterpreter.h>
#include <TRandom1.h>

#include <getopt.h>

using HistResult = ROOT::RDF::RResultPtr<ROOT::Experimental::RHist<ROOT::Experimental::RBinWithError>>;
using HistMap = ROOT::RDF::Experimental::RResultMap<ROOT::Experimental::RHist<ROOT::Experimental::RBinWithError>>;

template <typename T>
auto bookDummyObject(T& df, const std::string& name, int avgNumber) {
  return df
      .Define("n" + name, [avgNumber](ULong64_t ievt) { return UInt_t(ievt * 1337 % (2 * avgNumber)); }, {"rdfentry_"})
      .Define(name + "_pt",
              [avgNumber](UInt_t n, ULong64_t ievt) { return ROOT::VecOps::Linspace<float>(50 + 10.0 * ievt, 5.0, n); },
              {"n" + name, "rdfentry_"})
      .Define(
          name + "_eta", [avgNumber](UInt_t n) { return ROOT::VecOps::Linspace<float>(-2.5, 2.5, n); }, {"n" + name})
      .Define(
          name + "_phi", [avgNumber](UInt_t n) { return ROOT::VecOps::Linspace<float>(-M_PI, M_PI, n); }, {"n" + name})
      .Define(name + "_mass", [avgNumber](UInt_t n) { return ROOT::RVecF(n, 1.5f); }, {"n" + name})
      .Define(name + "_pdgId", [avgNumber](UInt_t n) { return ROOT::RVecI(n, 37); }, {"n" + name})
      .Define(name + "_charge", [avgNumber](UInt_t n) { return ROOT::RVecI(n, 0); }, {"n" + name})
      .Define(name + "_foo", [avgNumber](UInt_t n) { return ROOT::RVecF(n, 1.5f); }, {"n" + name})
      .Define(name + "_bar", [avgNumber](UInt_t n) { return ROOT::RVecF(n, 1.5f); }, {"n" + name})
      .Define(name + "_baz", [avgNumber](UInt_t n) { return ROOT::RVecF(n, 1.5f); }, {"n" + name})
      .Define(name + "_veryFancyIdWithLongName", [avgNumber](UInt_t n) { return ROOT::RVecF(n, 1.5f); }, {"n" + name})
      .Define(name + "_anotherLongName", [avgNumber](UInt_t n) { return ROOT::RVecF(n, 1.5f); }, {"n" + name});
}

template <typename T>
auto bookDummyNano(T&& df) {
  auto df1 = bookDummyObject(df, "Muon", 4);
  auto df2 = bookDummyObject(df1, "Electron", 3);
  auto df3 = bookDummyObject(df2, "Jet", 6);
  auto df4 = bookDummyObject(df3, "Photon", 2);
  auto df5 = bookDummyObject(df4, "Tau", 4);
  auto df6 = df5.Define("MET_pt", [](ULong64_t ievt) -> float { return 50.0 + 10.0 * (ievt % 77); }, {"rdfentry_"})
                 .Define("MET_phi",
                         [](ULong64_t ievt) -> float { return -M_PI + 2.0 * M_PI * (ievt % 100) / 100.0; },
                         {"rdfentry_"});
  auto df7 =
      df6.Define("genWeight", [](ULong64_t ievt) -> float { return 0.9 + 0.01 * (ievt % 20); }, {"rdfentry_"})
          .Define("Pileup_nTrueInt", [](ULong64_t ievt) -> UInt_t { return 45 + ((ievt * 7) % 30); }, {"rdfentry_"});
  return df7;
}

template <typename T>
auto bookDummyScaleFactor(T& df, const std::string& name, int selIndex, bool withSystematics) {
  auto df1 = df.Define(name + "_sf",
                       std::string() + "auto func = [](float pt, float eta, float phi) -> float {" +
                           "    return 0.95 + 0.05 * (1 - std::exp(-pt / 100.0)) - 0.02 * std::abs(eta) "
                           "+ 0.01 * std::sin(phi) + 0.001 * " +
                           std::to_string(selIndex) + ";" + "};\n" + "return ROOT::VecOps::Map(" + name + "_pt, " +
                           name + "_eta, " + name + "_phi, func);");
  if (withSystematics) {
    auto df2 = df1.Vary(
        name + "_sf",
        std::string() + "auto funcUp = [](float pt, float eta, float phi) -> float {" +
            "    return 0.98 + 0.05 * (1 - std::exp(-pt / 100.0)) - 0.02 * std::abs(eta) + 0.01 * std::sin(phi) + "
            "0.002 * " +
            std::to_string(selIndex) + ";" + "};\n" + "auto funcDown = [](float pt, float eta, float phi) -> float {" +
            "    return 0.92 + 0.05 * (1 - std::exp(-pt / 100.0)) - 0.02 * std::abs(eta) + 0.01 * std::sin(phi) - "
            "0.001 * " +
            std::to_string(selIndex) + ";" + "};\n" + "return ROOT::RVec<ROOT::RVecF>{" + "    ROOT::VecOps::Map(" +
            name + "_pt, " + name + "_eta, " + name + "_phi, funcUp)," + "    ROOT::VecOps::Map(" + name + "_pt, " +
            name + "_eta, " + name + "_phi, funcDown)" + "};",
        {"down", "up"},
        name + "_sf_uncertainty");
    return ROOT::RDF::AsRNode(df2);
  } else {
    return ROOT::RDF::AsRNode(df1);
  }
}

template <typename T>
auto bookDummyScaleFactor_cpp(T& df, const std::string& name, int selIndex, bool withSystematics) {
  auto df1 =
      df.Define(name + "_sf",
                [selIndex](const ROOT::RVecF& vpt, const ROOT::RVecF& veta, const ROOT::RVecF& vphi) -> ROOT::RVecF {
                  auto func = [selIndex](float pt, float eta, float phi) -> float {
                    return 0.95 + 0.05 * (1 - std::exp(-pt / 100.0)) - 0.02 * std::abs(eta) + 0.01 * std::sin(phi) +
                           0.001 * selIndex;
                  };
                  return ROOT::VecOps::Map(vpt, veta, vphi, func);
                },
                {name + "_pt", name + "_eta", name + "_phi"});
  if (withSystematics) {
    auto df2 = df1.Vary(
        name + "_sf",
        [selIndex](
            const ROOT::RVecF& vpt, const ROOT::RVecF& veta, const ROOT::RVecF& vphi) -> ROOT::RVec<ROOT::RVecF> {
          auto funcUp = [selIndex](float pt, float eta, float phi) -> float {
            return 0.98 + 0.05 * (1 - std::exp(-pt / 100.0)) - 0.02 * std::abs(eta) + 0.01 * std::sin(phi) +
                   0.002 * selIndex;
          };
          auto funcDown = [selIndex](float pt, float eta, float phi) -> float {
            return 0.92 + 0.05 * (1 - std::exp(-pt / 100.0)) - 0.02 * std::abs(eta) + 0.01 * std::sin(phi) -
                   0.001 * selIndex;
          };
          return ROOT::RVec<ROOT::RVecF>{ROOT::VecOps::Map(vpt, veta, vphi, funcUp),
                                         ROOT::VecOps::Map(vpt, veta, vphi, funcDown)};
        },
        {name + "_pt", name + "_eta", name + "_phi"},
        {"down", "up"},
        name + "_sf_uncertainty");
    return ROOT::RDF::AsRNode(df2);
  } else {
    return ROOT::RDF::AsRNode(df1);
  }
}

template <typename T>
auto bookDummyCalibration(T& df, const std::string& name, int selIndex, bool withSystematics) {
  auto df1 =
      df.Define(name + "_pt_corr",
                std::string() + "auto func = [](float pt, float eta) -> float {" +
                    "    return 1.0 + 0.01 * (1 - std::exp(-pt / 100.0)) + 0.02 * std::abs(eta) + 0.001 * " +
                    std::to_string(selIndex) + ";" + "};\n" + "return ROOT::VecOps::Map(" + name + "_pt, " + name +
                    "_eta, func);")
          .Define(name + "_mass_corr",
                  std::string() + "auto func = [](float mass, float pt, float eta) -> float {" +
                      "    return mass * (1.0 + 0.01 * (1 - std::exp(-pt / 100.0)) + 0.02 * std::abs(eta));" + "};\n" +
                      "return ROOT::VecOps::Map(" + name + "_mass, " + name + "_pt, " + name + "_eta, func);");
  ROOT::RDF::RNode df2 = df1;
  if (withSystematics) {
    df2 = ROOT::RDF::AsRNode(df1.Vary(name + "_pt_corr",
                                      std::string() + "return ROOT::RVec<ROOT::RVecF>{" + name + "_pt * (1.01 + 0.01*" +
                                          std::to_string(selIndex) + ")," + name + "_pt * (1.01 + 0.01*" +
                                          std::to_string(selIndex) + ")}",
                                      {"down", "up"},
                                      name + "_pt_corr_uncertainty"));
  }
  return df2.Redefine(name + "_pt", name + "_pt_corr * " + name + "_pt").Redefine(name + "_mass", name + "_mass_corr");
}

template <typename T>
auto bookDummyCalibration_cpp(T& df, const std::string& name, int selIndex, bool withSystematics) {
  auto df1 = df.Define(name + "_pt_corr",
                       [selIndex](const ROOT::RVecF& vpt, const ROOT::RVecF& veta) -> ROOT::RVecF {
                         auto func = [selIndex](float pt, float eta) -> float {
                           return 1.0 + 0.01 * (1 - std::exp(-pt / 100.0)) + 0.02 * std::abs(eta) + 0.001 * selIndex;
                         };
                         return ROOT::VecOps::Map(vpt, veta, func);
                       },
                       {name + "_pt", name + "_eta"})
                 .Define(name + "_mass_corr",
                         [](const ROOT::RVecF& vmass, const ROOT::RVecF& vpt, const ROOT::RVecF& veta) -> ROOT::RVecF {
                           auto func = [](float mass, float pt, float eta) -> float {
                             return mass * (1.0 + 0.01 * (1 - std::exp(-pt / 100.0)) + 0.02 * std::abs(eta));
                           };
                           return ROOT::VecOps::Map(vmass, vpt, veta, func);
                         },
                         {name + "_mass", name + "_pt", name + "_eta"});
  ROOT::RDF::RNode df2 = df1;
  if (withSystematics) {
    df2 = ROOT::RDF::AsRNode(df1.Vary(
        name + "_pt_corr",
        [selIndex](const ROOT::RVecF& vpt) -> ROOT::RVec<ROOT::RVecF> {
          return ROOT::RVec<ROOT::RVecF>{vpt * (1.01 + 0.01 * selIndex), vpt * (1.01 + 0.01 * selIndex)};
        },
        {name + "_pt"},
        {"down", "up"},
        name + "_pt_corr_uncertainty"));
  }
  return df2
      .Redefine(name + "_pt",
                [name](const ROOT::RVecF& vpt, const ROOT::RVecF& vpt_corr) -> ROOT::RVecF { return vpt_corr * vpt; },
                {name + "_pt", name + "_pt_corr"})
      .Redefine(name + "_mass",
                [name](const ROOT::RVecF& vmass_corr) -> ROOT::RVecF { return vmass_corr; },
                {name + "_mass_corr"});
}

template <typename T>
auto bookSubselection(T& df,
                      const std::string& name,
                      const std::string& mask,
                      const std::vector<std::string>& columns,
                      bool check = false) {
  auto df1 = ROOT::RDF::AsRNode(df.Define("nGood" + name, "Sum(" + name + "_" + mask + ")"));
  auto cols = check ? df.GetColumnNames() : ROOT::RDF::ColumnNames_t{};
  for (const auto& col : columns) {
    if (check && std::find(cols.begin(), cols.end(), name + "_" + col) == cols.end()) {
      continue;  // Skip if the column does not exist in the DataFrame
    }
    df1 = ROOT::RDF::AsRNode(df1.Define("Good" + name + "_" + col, name + "_" + col + "[" + name + "_" + mask + "]"));
  }
  return df1;
}

template <typename T>
auto bookSubselection_cpp(T& df,
                          const std::string& name,
                          const std::string& mask,
                          const std::vector<std::string>& floatColumns,
                          const std::vector<std::string>& intColumns,
                          bool check = false) {
  auto df1 = ROOT::RDF::AsRNode(df.Define(
      "nGood" + name, [](const ROOT::RVecI& v) -> UInt_t { return ROOT::VecOps::Sum(v); }, {name + "_" + mask}));
  auto cols = check ? df.GetColumnNames() : ROOT::RDF::ColumnNames_t{};
  for (const auto& col : floatColumns) {
    if (check && std::find(cols.begin(), cols.end(), name + "_" + col) == cols.end()) {
      continue;  // Skip if the column does not exist in the DataFrame
    }
    df1 = ROOT::RDF::AsRNode(df1.Define("Good" + name + "_" + col,
                                        [](const ROOT::RVecF& v, const ROOT::RVecI& m) -> ROOT::RVecF { return v[m]; },
                                        {name + "_" + col, name + "_" + mask}));
  }
  for (const auto& col : intColumns) {
    if (check && std::find(cols.begin(), cols.end(), name + "_" + col) == cols.end()) {
      continue;  // Skip if the column does not exist in the DataFrame
    }
    df1 = ROOT::RDF::AsRNode(df1.Define("Good" + name + "_" + col,
                                        [](const ROOT::RVecI& v, const ROOT::RVecI& m) -> ROOT::RVecI { return v[m]; },
                                        {name + "_" + col, name + "_" + mask}));
  }
  return df1;
}

template <typename T>
auto bookDummyObjectSelection(
    T& df, const std::string& name, int objIndex, int eraIndex, int selIndex, bool withSystematics) {
  auto df1 = bookDummyCalibration(df, name, objIndex + 10 * eraIndex, withSystematics);
  auto df2 = bookDummyScaleFactor(df1, name, objIndex + 10 * eraIndex, withSystematics);
  auto df3 = df2.Define(name + "_selected",
                        name + "_pt > " + std::to_string(20.0 + selIndex + 10 * eraIndex) + " && " + "abs(" + name +
                            "_eta) < 2.5 && " + "" + name + "_veryFancyIdWithLongName > 0.5 && " + "" + name +
                            "_baz > 0.5 && " + "abs(" + name + "_foo) < ROOT::VecOps::Where(" + name +
                            "_anotherLongName > 0.0, 1.5, 0.5)");
  auto df4 =
      bookSubselection(df3,
                       name,
                       "selected",
                       {"pt", "eta", "phi", "mass", "pdgId", "charge", "foo", "bar", "veryFancyIdWithLongName", "sf"},
                       true);
  auto df5 = df4.Define("Good" + name + "_p4",
                        "ROOT::VecOps::Construct<ROOT::Math::PtEtaPhiMVector>(Good" + name + "_pt, Good" + name +
                            "_eta, Good" + name + "_phi, Good" + name + "_mass)");
  auto df6 = df5.Define("Good" + name + "_sf_total", std::string("ROOT::VecOps::Product(Good") + name + "_sf)");
  return df6;
}

template <typename T>
auto bookDummyObjectSelection_cpp(
    T& df, const std::string& name, int objIndex, int eraIndex, int selIndex, bool withSystematics) {
  auto df1 = bookDummyCalibration_cpp(df, name, objIndex + 10 * eraIndex, withSystematics);
  auto df2 = bookDummyScaleFactor_cpp(df1, name, objIndex + 10 * eraIndex, withSystematics);
  auto df3 = df2.Define(name + "_selected",
                        [selIndex, eraIndex](const ROOT::RVecF& vpt,
                                             const ROOT::RVecF& eta,
                                             const ROOT::RVecF& floatId,
                                             const ROOT::RVecF& floatBaz,
                                             const ROOT::RVecF& floatFoo,
                                             const ROOT::RVecF& floatALN) -> ROOT::RVecI {
                          return vpt > (20.0 + selIndex + 10 * eraIndex) && abs(eta) < 2.5 && floatId > 0.5 &&
                                 floatBaz > 0.5 && abs(floatFoo) < ROOT::VecOps::Where(floatALN > 0.0, 1.5, 0.5);
                        },
                        {name + "_pt",
                         name + "_eta",
                         name + "_veryFancyIdWithLongName",
                         name + "_baz",
                         name + "_foo",
                         name + "_anotherLongName"});
  auto df4 = bookSubselection_cpp(df3,
                                  name,
                                  "selected",
                                  {"pt", "eta", "phi", "mass", "foo", "bar", "veryFancyIdWithLongName", "sf"},
                                  {"pdgId", "charge"},
                                  true);
  auto df5 =
      df4.Define("Good" + name + "_p4",
                 [](const ROOT::RVecF& pt, const ROOT::RVecF& eta, const ROOT::RVecF& phi, const ROOT::RVecF& mass) {
                   return ROOT::VecOps::Construct<ROOT::Math::PtEtaPhiMVector>(pt, eta, phi, mass);
                 },
                 {"Good" + name + "_pt", "Good" + name + "_eta", "Good" + name + "_phi", "Good" + name + "_mass"});
  auto df6 = df5.Define("Good" + name + "_sf_total",
                        [](const ROOT::RVecF& sf) -> float { return ROOT::VecOps::Product(sf); },
                        {"Good" + name + "_sf"});
  return df6;
}

template <typename T>
auto bookDummySelection(T& df0, const std::string& name, int selIndex, int eraIndex, bool withSystematics) {
  auto df1 = bookDummyObjectSelection(df0, "Muon", 1, eraIndex, selIndex, withSystematics);
  auto df2 = bookDummyObjectSelection(df1, "Electron", 2, eraIndex, selIndex, withSystematics);
  auto df3 = bookDummyObjectSelection(df2, "Jet", 3, eraIndex, selIndex, withSystematics);
  auto df4 = bookDummyObjectSelection(df3, "Photon", 4, eraIndex, selIndex, withSystematics);
  auto df5 = bookDummyObjectSelection(df4, "Tau", 5, eraIndex, selIndex, withSystematics);
  // now let's do some more random but realistic operations
  auto df6 = df5.Define("minMll",
                        std::string() + "auto minMll = std::numeric_limits<float>::max();" +
                            "for (size_t i = 0, n = GoodMuon_p4.size(); i < n; ++i) {" +
                            "   for (size_t j = i + 1; j < n; ++j) {" +
                            "      if (GoodMuon_charge[i] * GoodMuon_charge[j] >= 0) continue;" +
                            "      minMll = std::min<float>((GoodMuon_p4[i] + GoodMuon_p4[j]).M(), minMll);" + "   }" +
                            "}" + "return minMll;")
                 .Filter("minMll > 12.0 + " + std::to_string(selIndex), "cut_minMll")
                 .Filter("MET_pt > 30.0 + " + std::to_string(selIndex), "cut_MET_pt")
                 .Filter("nGoodMuon + nGoodElectron > 0", "cut_nGoodObjects")
                 .Filter("Sum(GoodJet_pt) > 100.0 + " + std::to_string(selIndex), "cut_SumGoodJet_pt");
  auto df7 = df6.Define("weight",
                        "xsec * genWeight * GoodMuon_sf_total * GoodElectron_sf_total * GoodJet_sf_total * "
                        "GoodPhoton_sf_total * GoodTau_sf_total");
  return df7;
}

template <typename T>
auto bookDummySelection_cpp(T& df0, const std::string& name, int selIndex, int eraIndex, bool withSystematics) {
  auto df1 = bookDummyObjectSelection_cpp(df0, "Muon", 1, eraIndex, selIndex, withSystematics);
  auto df2 = bookDummyObjectSelection_cpp(df1, "Electron", 2, eraIndex, selIndex, withSystematics);
  auto df3 = bookDummyObjectSelection_cpp(df2, "Jet", 3, eraIndex, selIndex, withSystematics);
  auto df4 = bookDummyObjectSelection_cpp(df3, "Photon", 4, eraIndex, selIndex, withSystematics);
  auto df5 = bookDummyObjectSelection_cpp(df4, "Tau", 5, eraIndex, selIndex, withSystematics);
  // now let's do some more random but realistic operations
  auto df6 =
      df5.Define("minMll",
                 [](const ROOT::RVec<ROOT::Math::PtEtaPhiMVector>& GoodMuon_p4,
                    const ROOT::RVecI& GoodMuon_charge) -> float {
                   float minMll = std::numeric_limits<float>::max();
                   for (size_t i = 0, n = GoodMuon_p4.size(); i < n; ++i) {
                     for (size_t j = i + 1; j < n; ++j) {
                       if (GoodMuon_charge[i] * GoodMuon_charge[j] >= 0)
                         continue;
                       minMll = std::min<float>((GoodMuon_p4[i] + GoodMuon_p4[j]).M(), minMll);
                     }
                   }
                   return minMll;
                 },
                 {"GoodMuon_p4", "GoodMuon_charge"})
          .Filter([selIndex](float minMll) -> bool { return minMll > 12.0 + static_cast<float>(selIndex); },
                  {"minMll"},
                  "cut_minMll")
          .Filter([selIndex](float MET_pt) -> bool { return MET_pt > 30.0 + static_cast<float>(selIndex); },
                  {"MET_pt"},
                  "cut_MET_pt")
          .Filter([selIndex](UInt_t nGoodMuon, UInt_t nGoodElectron) -> bool { return nGoodMuon + nGoodElectron > 0; },
                  {"nGoodMuon", "nGoodElectron"},
                  "cut_nGoodObjects")
          .Filter(
              [selIndex](const ROOT::RVecF& GoodJet_pt) -> bool {
                return Sum(GoodJet_pt) > 100.0 + static_cast<float>(selIndex);
              },
              {"GoodJet_pt"},
              "cut_SumGoodJet_pt");
  auto df7 = df6.Define("weight",
                        [](float xsec,
                           float genWeight,
                           float GoodMuon_sf_total,
                           float GoodElectron_sf_total,
                           float GoodJet_sf_total,
                           float GoodPhoton_sf_total,
                           float GoodTau_sf_total) -> float {
                          return xsec * genWeight * GoodMuon_sf_total * GoodElectron_sf_total * GoodJet_sf_total *
                                 GoodPhoton_sf_total * GoodTau_sf_total;
                        },
                        {"xsec",
                         "genWeight",
                         "GoodMuon_sf_total",
                         "GoodElectron_sf_total",
                         "GoodJet_sf_total",
                         "GoodPhoton_sf_total",
                         "GoodTau_sf_total"});
  return df7;
}

template <typename T>
std::vector<HistResult> bookPlots(T& df) {
  std::vector<HistResult> results;
  for (const auto& name : {"Muon", "Electron", "Jet", "Photon", "Tau"}) {
    results.emplace_back(df.Hist(21, {-0.5, 20.5}, std::string("nGood") + name, "weight"));
    results.emplace_back(df.Hist(50, {0., 250.0}, std::string("Good") + name + "_pt", "weight"));
    results.emplace_back(df.Define(std::string("Good") + name + "_abseta",
                                   [](const ROOT::RVecF& e) { return abs(e); },
                                   {std::string("Good") + name + "_eta"})
                             .Hist(50, {0., 5.0}, std::string("Good") + name + "_abseta", "weight"));
    results.emplace_back(df.Hist(50, {-M_PI, M_PI}, std::string("Good") + name + "_phi", "weight"));
    results.emplace_back(df.Hist(50, {0., 50.0}, std::string("Good") + name + "_mass", "weight"));
  }
  return results;
}

template <typename T = float>
HistResult bookVPlot_cpp(ROOT::RDF::RNode& df,
                         uint64_t nBins,
                         std::pair<double, double> xRange,
                         const std::string& name,
                         const std::string_view& weight) {
  return df.template Hist<ROOT::Experimental::RBinWithError, ROOT::VecOps::RVec<T>, float>(
      nBins, {xRange.first, xRange.second}, name, weight);
}
template <typename T = float>
HistResult bookPlot_cpp(ROOT::RDF::RNode& df,
                        uint64_t nBins,
                        std::pair<double, double> xRange,
                        const std::string& name,
                        const std::string_view& weight) {
  return df.template Hist<ROOT::Experimental::RBinWithError, T, float>(
      nBins, {xRange.first, xRange.second}, name, weight);
}
template <typename T>
std::vector<HistResult> bookPlots_cpp(T& df) {
  std::vector<HistResult> results;
  for (const auto& name : {"Muon", "Electron", "Jet", "Photon", "Tau"}) {
    auto df1 = df.Define(std::string("Good") + name + "_abseta",
                         [](const ROOT::RVecF& e) { return abs(e); },
                         {std::string("Good") + name + "_eta"});
    results.emplace_back(bookPlot_cpp<UInt_t>(df, 21, {-0.5, 20.5}, std::string("nGood") + name, "weight"));
    results.emplace_back(bookVPlot_cpp(df, 50, {0., 250.0}, std::string("Good") + name + "_pt", "weight"));
    results.emplace_back(bookVPlot_cpp(df1, 50, {0., 5.0}, std::string("Good") + name + "_abseta", "weight"));
    results.emplace_back(bookVPlot_cpp(df, 50, {-M_PI, M_PI}, std::string("Good") + name + "_phi", "weight"));
    results.emplace_back(bookVPlot_cpp(df, 50, {0., 50.0}, std::string("Good") + name + "_mass", "weight"));
  }
  return results;
}
unsigned long wasteTime(unsigned int seed, unsigned int waste) {
  auto t0 = std::chrono::high_resolution_clock::now();
  TRandom1 slowRand(seed);  // intentionally use the slow TRandom1 to waste time
  while (slowRand.Gaus() < waste)
    ;
  auto t1 = std::chrono::high_resolution_clock::now();
  return std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
}

int main(int argc, char** argv) {
  // declare command line options
  unsigned int nSelections = 1, nSamples = 1, nEras = 1, nEvents = 1000, nThreads = 0, verbose = 0, nWaste = 0;
  bool systematics = false, trees = false, existingTrees = false, cpp = false, noRun = false;
  std::vector<ROOT::ELogLevel> verbosityLevels{
      ROOT::ELogLevel::kWarning, ROOT::ELogLevel::kInfo, ROOT::ELogLevel::kDebug, ROOT::ELogLevel::kDebug + 20};
  std::string perfFifo, outputDir = ".";

  for (;;) {
    int this_option_optind = optind ? optind : 1;
    int option_index = 0;
    static struct option long_options[] = {{"selections", required_argument, nullptr, 's'},
                                           {"samples", required_argument, nullptr, 'n'},
                                           {"events", required_argument, nullptr, 'N'},
                                           {"eras", required_argument, nullptr, 'e'},
                                           {"threads", required_argument, nullptr, 'j'},
                                           {"syst", no_argument, nullptr, 'S'},
                                           {"verbose", no_argument, nullptr, 'v'},
                                           {"trees", no_argument, nullptr, 't'},
                                           {"existing-trees", no_argument, nullptr, '1'},
                                           {"waste", required_argument, nullptr, 'w'},
                                           {"out", required_argument, nullptr, 'o'},
                                           {"perf-fifo", required_argument, nullptr, 'P'},
                                           {"cpp", no_argument, nullptr, 'c'},
                                           {"no-run", no_argument, nullptr, 'p'},
                                           {"help", no_argument, nullptr, 'h'},
                                           {nullptr, 0, nullptr, 0}};

    int optc = getopt_long(argc, argv, "s:n:e:N:j:w:P:o:Svhtcp1", long_options, &option_index);
    if (optc == -1)
      break;

    switch (optc) {
      case 's':
        nSelections = std::stoi(optarg);
        break;
      case 'e':
        nEras = std::stoi(optarg);
        break;
      case 'n':
        nSamples = std::stoi(optarg);
        break;
      case 'N':
        nEvents = std::stoi(optarg);
        break;
      case 'j':
        nThreads = std::stoi(optarg);
        break;
      case 'w':
        nWaste = std::stoi(optarg);
        break;
      case 'o':
        outputDir = optarg;
        break;
      case 'P':
        perfFifo = optarg;
        break;
      case 'S':
        systematics = true;
        break;
      case 'p':
        noRun = true;
        break;
      case 'v':
        if (verbose < verbosityLevels.size() - 1) {
          verbose++;
        } else {
          std::cerr << "Warning: verbosity level " << verbose + 1 << " is not supported, using maximum level "
                    << verbosityLevels.size() - 1 << std::endl;
        }
        break;
      case 't':
        trees = true;
        break;
      case '1':
        existingTrees = true;
        break;
      case 'c':
        cpp = true;
        break;
      case 'h':
      default:
        std::cout << "Usage: " << argv[0]
                  << " [-s nSelections] [-n nSamples] [-e nEras] [-N nEvents] [-j nThreads] [--syst] [-v[v[v]]]"
                  << std::endl;
        return (optc == 'h') ? 0 : 1;
    }
  }
  verbose = std::min(verbose, unsigned(verbosityLevels.size() - 1));
  if (nThreads == 0) {
    ROOT::EnableThreadSafety();
  } else {
    ROOT::EnableImplicitMT(nThreads);
  }
  gInterpreter->ProcessLine(".O3");
  gInterpreter->Declare("#include <ROOT/RVec.hxx>");
  std::cout << "Running with " << nSelections << " selections, " << nSamples << " samples (" << nEras << " eras), "
            << nEvents << " events, and " << (nThreads == 0 ? "thread safety" : std::to_string(nThreads) + " threads")
            << (cpp ? " using C++ lambdas" : "") << (systematics ? ", with systematics" : "")
            << (verbose ? ", verbosity " + std::to_string(verbose) : std::string("")) << std::endl;
  ROOT::RLogScopedVerbosity logSentry(ROOT::Detail::RDF::RDFLogChannel(), verbosityLevels[verbose]);
  std::vector<std::unique_ptr<ROOT::RDataFrame>> allDfs;
  std::vector<ROOT::RDF::RNode> nanoDfs;
  std::vector<std::vector<ROOT::RDF::RNode>> selectionDfs(nSamples);
  std::vector<std::vector<HistResult>> allResults;
  std::vector<std::vector<HistMap>> allVariations;
  std::vector<ROOT::RDF::RResultHandle> allCounts;
  std::vector<unsigned long> allWasteTimes;
  auto t0 = std::chrono::high_resolution_clock::now();
  if (existingTrees) {
    std::cout << "Using existing dummy trees for each sample..." << std::endl;
    trees = true;
  } else {
    for (unsigned int sample = 0; sample < nSamples; ++sample) {
      allDfs.push_back(std::make_unique<ROOT::RDataFrame>(nEvents));
      nanoDfs.push_back(bookDummyNano(allDfs.back()->Define("xsec", []() { return 1.0f; })));
      allCounts.push_back(nanoDfs.back().Count());
    }
    if (trees) {
      std::cout << "Writing out dummy trees for each sample..." << std::endl;
      for (unsigned int sample = 0; sample < nSamples; ++sample) {
        nanoDfs[sample].Snapshot("Events", outputDir + "/dummy_" + std::to_string(sample) + ".root");
      }
      allDfs.clear();
      nanoDfs.clear();
      allCounts.clear();
    }
  }
  FILE* perfFifoFile = nullptr;
  if (!perfFifo.empty()) {
    printf("Using FIFO %s for controlling PERF...\n", perfFifo.c_str());
    perfFifoFile = fopen(perfFifo.c_str(), "w");
    if (!perfFifoFile) {
      std::cerr << "Error: could not open FIFO " << perfFifo << " for writing: " << strerror(errno) << std::endl;
      return 1;
    }
    fprintf(perfFifoFile, "enable\n");
    fflush(perfFifoFile);
  }
  auto t1 = std::chrono::high_resolution_clock::now();
  if (nThreads == 0) {
    for (unsigned int sample = 0; sample < nSamples; ++sample) {
      if (trees) {
        allDfs.push_back(
            std::make_unique<ROOT::RDataFrame>("Events", outputDir + "/dummy_" + std::to_string(sample) + ".root"));
        allCounts.push_back(allDfs.back()->Count());
      }
      ROOT::RDF::RNode df = trees ? (*allDfs[sample]) : nanoDfs[sample];
      auto& selDfs = selectionDfs[sample];
      int era = sample % nEras;
      allWasteTimes.push_back(nWaste ? wasteTime(sample, nWaste) : 0);
      for (unsigned int sel = 0; sel < nSelections; ++sel) {
        if (cpp) {
          selDfs.push_back(bookDummySelection_cpp(df, "Selection", sel, era, systematics));
        } else {
          selDfs.push_back(bookDummySelection(df, "Selection", sel, era, systematics));
        }
        if (nWaste) {
          allWasteTimes.back() += wasteTime(sample, nWaste / 2);
        }
        allResults.push_back(cpp ? bookPlots_cpp(selDfs.back()) : bookPlots(selDfs.back()));
      }
    }
    if (systematics) {
      allVariations.resize(allResults.size());
      for (unsigned int iplotset = 0; iplotset < allResults.size(); ++iplotset) {
        auto& plots = allResults[iplotset];
        auto& vars = allVariations[iplotset];
        for (auto& plot : plots) {
          vars.push_back(ROOT::RDF::Experimental::VariationsFor(plot));
        }
      }
    }
  } else {
    allResults.resize(nSamples * nSelections);
    allVariations.resize(nSamples);
    allWasteTimes.resize(nSamples, 0);
    if (trees)
      allDfs.resize(nSamples);
    ROOT::TThreadExecutor pool;
    pool.Foreach(
        [&](unsigned int sample) {
          if (trees) {
            allDfs[sample] =
                std::make_unique<ROOT::RDataFrame>("Events", outputDir + "/dummy_" + std::to_string(sample) + ".root");
          }
          ROOT::RDF::RNode df = trees ? (*allDfs[sample]) : nanoDfs[sample];
          auto& selDfs = selectionDfs[sample];
          int era = sample % nEras;
          allWasteTimes[sample] = nWaste ? wasteTime(sample, nWaste) : 0;
          for (unsigned int sel = 0; sel < nSelections; ++sel) {
            if (cpp) {
              selDfs.push_back(bookDummySelection_cpp(df, "Selection", sel, era, systematics));
            } else {
              selDfs.push_back(bookDummySelection(df, "Selection", sel, era, systematics));
            }
            if (nWaste) {
              allWasteTimes[sample] += wasteTime(sample, nWaste / 2);
            }
            allResults[sample * nSelections + sel] = cpp ? bookPlots_cpp(selDfs.back()) : bookPlots(selDfs.back());
          }
          if (systematics) {
            auto& vars = allVariations[sample];
            for (unsigned int sel = 0; sel < nSelections; ++sel) {
              for (auto& plot : allResults[sample * nSelections + sel]) {
                vars.push_back(ROOT::RDF::Experimental::VariationsFor(plot));
              }
            }
          }
        },
        ROOT::TSeqU(nSamples));
    if (trees) {
      for (auto& df : allDfs)
        allCounts.push_back(df->Count());
    }
  }
  auto t2 = std::chrono::high_resolution_clock::now();
  if (!perfFifo.empty()) {
    fprintf(perfFifoFile, "disable\n");
    fflush(perfFifoFile);
    fclose(perfFifoFile);
  }
  // create and execute a dummy RDF to force a JIT
  auto ndummy = ROOT::RDataFrame(1).Count().GetValue();
  auto t3 = std::chrono::high_resolution_clock::now();
  if (!noRun) {
    ROOT::RDF::RunGraphs(allCounts);
  }
  auto t4 = std::chrono::high_resolution_clock::now();
  double tcreate = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count() / 1000.0;
  double tbook = std::chrono::duration_cast<std::chrono::microseconds>(t2 - t1).count() / 1000.0;
  double tjit = std::chrono::duration_cast<std::chrono::microseconds>(t3 - t2).count() / 1000.0;
  double trun = std::chrono::duration_cast<std::chrono::microseconds>(t4 - t3).count() / 1000.0;
  if (!existingTrees) {
    printf("Time to create: %7.4f s (%7.2f ms per sample)\n", tcreate / 1000.0, tcreate / nSamples);
  }
  printf("Time to book  : %7.4f s (%7.2f ms per sample, %7.2f ms per selection)\n",
         tbook / 1000.0,
         tbook / nSamples,
         tbook / (nSamples * nSelections));
  if (nWaste) {
    double twaste = std::accumulate(allWasteTimes.begin(), allWasteTimes.end(), 0UL) / 1000.0 / std::max(1u, nThreads);
    printf("  pure booking: %7.4f s (%7.2f ms per sample, %7.2f ms per selection)\n",
           (tbook - twaste) / 1000.0,
           (tbook - twaste) / nSamples,
           (tbook - twaste) / (nSamples * nSelections));
    printf("  waste delays: %7.4f s (%7.2f ms per sample, %7.2f ms per selection)\n",
           twaste / 1000.0,
           twaste / nSamples,
           twaste / (nSamples * nSelections));
  }
  printf("Time to JIT   : %7.4f s (%7.2f ms per sample, %7.2f ms per selection)\n",
         tjit / 1000.0,
         tjit / nSamples,
         tjit / (nSamples * nSelections));
  if (!noRun) {
    printf("Time to run   : %7.4f s (%7.2f ms per sample, %7.2f ms per selection)\n",
           trun / 1000.0,
           trun / nSamples,
           trun / (nSamples * nSelections));
  }

  return 0;
}