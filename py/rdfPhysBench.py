import math
import time
from typing import Any

import ROOT


def bookDummyObject(dfs: list[Any], name: str, avgNumber: int) -> None:
    dfs.append(dfs[-1].Define(f"n{name}", f"UInt_t(rdfentry_ * 1337 % (2 * {avgNumber}))"))
    dfs.append(
        dfs[-1].Define(
            f"{name}_pt",
            f"ROOT::VecOps::Linspace<float>(50 + 10.0 * rdfentry_, 5.0, n{name})",
        )
    )
    dfs.append(dfs[-1].Define(f"{name}_eta", f"ROOT::VecOps::Linspace<float>(-2.5, 2.5, n{name})"))
    dfs.append(dfs[-1].Define(f"{name}_phi", f"ROOT::VecOps::Linspace<float>(-M_PI, M_PI, n{name})"))
    dfs.append(dfs[-1].Define(f"{name}_mass", f"ROOT::RVecF(n{name}, 1.5f);"))
    dfs.append(dfs[-1].Define(f"{name}_pdgId", f"ROOT::RVecI(n{name}, 37);"))
    dfs.append(dfs[-1].Define(f"{name}_charge", f"ROOT::RVecI(n{name}, 0);"))
    for fvar in "foo", "bar", "baz", "veryFancyIdWithLongName", "anotherLongName":
        dfs.append(dfs[-1].Define(f"{name}_{fvar}", f"ROOT::RVecF(n{name}, 1.5f);"))


def bookDummyNano(dfs: list[Any]) -> list[Any]:
    bookDummyObject(dfs, "Muon", 4)
    bookDummyObject(dfs, "Electron", 3)
    bookDummyObject(dfs, "Jet", 6)
    bookDummyObject(dfs, "Photon", 2)
    bookDummyObject(dfs, "Tau", 4)
    dfs.append(dfs[-1].Define("MET_pt", "float(50.0 + 10.0 * (rdfentry_ % 77));"))
    dfs.append(dfs[-1].Define("MET_phi", "float(-M_PI + 2.0 * M_PI * (rdfentry_ % 100) / 100.0);"))
    dfs.append(dfs[-1].Define("genWeight", "float(0.9 + 0.01 * (rdfentry_ % 20));"))
    dfs.append(dfs[-1].Define("Pileup_nTrueInt", "UInt_t(45 + ((rdfentry_ * 7) % 30));"))
    return dfs


def bookDummyScaleFactor(dfs: list[Any], name: str, selIndex: int, withSystematics: bool) -> None:
    dfs.append(
        dfs[-1].Define(
            name + "_sf",
            f"""auto func = [](float pt, float eta, float phi) -> float {{
                                         return 0.95 + 0.05 * (1 - std::exp(-pt / 100.0)) - 0.02 * std::abs(eta) + 0.01 * std::sin(phi) + 0.001 * {selIndex};
                                }};
                                return ROOT::VecOps::Map({name}_pt, {name}_eta, {name}_phi, func);""",
        )
    )
    if withSystematics:
        dfs.append(
            dfs[-1].Vary(
                f"{name}_sf",
                f"""auto funcUp = [](float pt, float eta, float phi) -> float {{
                return 0.98 + 0.05 * (1 - std::exp(-pt / 100.0)) - 0.02 * std::abs(eta) + 0.01 * std::sin(phi) + .002 * {selIndex};
            }};
            auto funcDown = [](float pt, float eta, float phi) -> float {{
                return 0.92 + 0.05 * (1 - std::exp(-pt / 100.0)) - 0.02 * std::abs(eta) + 0.01 * std::sin(phi) - 0.001 * {selIndex};
            }};
            return ROOT::RVec<ROOT::RVecF>{{
                    ROOT::VecOps::Map({name}_pt, {name}_eta, {name}_phi, funcUp),
                    ROOT::VecOps::Map({name}_pt, {name}_eta, {name}_phi, funcDown)}};""",
                variationTags=["down", "up"],
                variationName=f"{name}_sf_uncertainty",
            )
        )
    # print(f"Booked bookDummyScaleFactor for {name} with selection index {selIndex}, systematics: {withSystematics}. dfs length: {len(dfs)}")


def bookDummyScaleFactor_outline(dfs: list[Any], name: str, selIndex: int, withSystematics: bool) -> None:
    dfs.append(dfs[-1].Define(f"{name}_sf", f"dummy_SF({name}_pt, {name}_eta, {name}_phi, {selIndex})"))
    if withSystematics:
        dfs.append(
            dfs[-1].Vary(
                f"{name}_sf",
                f"dummy_SF_vars({name}_pt, {name}_eta, {name}_phi, {selIndex})",
                variationTags=["down", "up"],
                variationName=f"{name}_sf_uncertainty",
            )
        )
    # print(f"Booked bookDummyScaleFactor for {name} with selection index {selIndex}, systematics: {withSystematics}. dfs length: {len(dfs)}")


def bookDummyScaleFactor_fetch(dfs: list[Any], name: str, objIndex: int, eraIndex: int, withSystematics: bool) -> None:
    dfs.append(dfs[-1].Define(f"{name}_sf", getattr(ROOT, f"dummy_SF_{objIndex}_{eraIndex}"), [f"{name}_pt", f"{name}_eta", f"{name}_phi"]))
    if withSystematics:
        dfs.append(
            dfs[-1].Vary(
                f"{name}_sf",
                getattr(ROOT, f"dummy_SF_vars_{objIndex}_{eraIndex}")[f"{name}_pt", f"{name}_eta", f"{name}_phi"],
                variationTags=["down", "up"],
                variationName=f"{name}_sf_uncertainty",
            )
        )
    # print(f"Booked bookDummyScaleFactor for {name} with selection index {selIndex}, systematics: {withSystematics}. dfs length: {len(dfs)}")


def bookDummyCalibration(dfs: list[Any], name: str, selIndex: int, withSystematics: bool) -> None:
    dfs.append(
        dfs[-1].Define(
            name + "_pt_corr",
            f"""auto func = [](float pt, float eta) -> float {{
                                        return 1.0 + 0.01 * (1 - std::exp(-pt / 100.0)) + 0.02 * std::abs(eta) + 0.001 * {selIndex};
                                  }};
                                  return ROOT::VecOps::Map({name}_pt, {name}_eta, func);""",
        )
    )
    dfs.append(
        dfs[-1].Define(
            name + "_mass_corr",
            f"""auto func = [](float mass, float pt, float eta) -> float {{
                                        return mass * (1.0 + 0.01 * (1 - std::exp(-pt / 100.0)) + 0.02 * std::abs(eta));
                                }};
                                return ROOT::VecOps::Map({name}_mass, {name}_pt, {name}_eta, func);""",
        )
    )
    if withSystematics:
        dfs.append(
            dfs[-1].Vary(
                name + "_pt_corr",
                f"""return ROOT::RVec<ROOT::RVecF>{{
                                           {name}_pt * (1.01 + 0.01*{selIndex}),
                                           {name}_pt * (1.01 + 0.01*{selIndex})}}""",
                variationTags=["down", "up"],
                variationName=f"{name}_pt_corr_uncertainty",
            )
        )
    dfs.append(dfs[-1].Redefine(name + "_pt", name + "_pt_corr * " + name + "_pt"))
    dfs.append(dfs[-1].Redefine(name + "_mass", name + "_mass_corr"))
    # print(f"Booked bookDummyCalibration for {name} with selection index {selIndex}, systematics: {withSystematics}. dfs length: {len(dfs)}")


def bookSubselection(dfs: list[Any], name: str, mask: str, columns: list[str], check: bool = False) -> None:
    dfs.append(dfs[-1].Define("nGood" + name, f"Sum({name}_{mask})"))
    dsCols = {str(s) for s in dfs[-1].GetColumnNames()} if check else set()
    for col in columns:
        if check and f"{name}_{col}" not in dsCols:
            continue  # Skip if the column does not exist in the DataFrame
        dfs.append(dfs[-1].Define(f"Good{name}_{col}", f"{name}_{col}[{name}_{mask}]"))
    # print(f"Booked subselection for {name} with mask {mask} and columns {columns}. dfs length: {len(dfs)}")


def bookSubselection_fetch(dfs: list[Any], name: str, mask: str, floats: list[str], ints: list[str], check: bool = False) -> None:
    dfs.append(dfs[-1].Define("nGood" + name, f"Sum({name}_{mask})"))
    dsCols = {str(s) for s in dfs[-1].GetColumnNames()} if check else set()
    skim_rvF = ROOT.skim_rv[float]
    skim_rvI = ROOT.skim_rv[int]
    for col in floats:
        if check and f"{name}_{col}" not in dsCols:
            continue  # Skip if the column does not exist in the DataFrame
        dfs.append(dfs[-1].Define(f"Good{name}_{col}", skim_rvF, [f"{name}_{col}", f"{name}_{mask}"]))
    for col in ints:
        if check and f"{name}_{col}" not in dsCols:
            continue  # Skip if the column does not exist in the DataFrame
        dfs.append(dfs[-1].Define(f"Good{name}_{col}", skim_rvI, [f"{name}_{col}", f"{name}_{mask}"]))
    # print(f"Booked subselection for {name} with mask {mask} and columns {columns}. dfs length: {len(dfs)}")


def bookDummyObjectSelection(
    dfs: list[Any],
    name: str,
    objIndex: int,
    eraIndex: int,
    selIndex: int,
    withSystematics: bool,
):
    bookDummyCalibration(dfs, name, objIndex + 10 * eraIndex, withSystematics)
    bookDummyScaleFactor(dfs, name, objIndex + 10 * eraIndex, withSystematics)
    dfs.append(
        dfs[-1].Define(
            f"{name}_selected",
            f"""{name}_pt > {20.0 + selIndex + 10 * eraIndex} && abs({name}_eta) < 2.5 &&
                {name}_veryFancyIdWithLongName > 0.5 && {name}_baz > 0.5 && 
                abs({name}_foo) < ROOT::VecOps::Where({name}_anotherLongName > 0.0, 1.5, 0.5)""",
        )
    )
    bookSubselection(
        dfs,
        name,
        "selected",
        [
            "pt",
            "eta",
            "phi",
            "mass",
            "pdgId",
            "charge",
            "foo",
            "bar",
            "veryFancyIdWithLongName",
            "sf",
        ],
        True,
    )
    dfs.append(
        dfs[-1].Define(
            f"Good{name}_p4",
            f"ROOT::VecOps::Construct<ROOT::Math::PtEtaPhiMVector>(Good{name}_pt, Good{name}_eta, Good{name}_phi, Good{name}_mass)",
        )
    )
    dfs.append(dfs[-1].Define(f"Good{name}_sf_total", f"ROOT::VecOps::Product(Good{name}_sf)"))
    # print(f"Booked dummy object selection for {name}: objIndex={objIndex}, eraIndex={eraIndex}, selIndex={selIndex}, withSystematics={withSystematics}. dfs length: {len(dfs)}")


def bookDummyObjectSelection_outline(
    dfs: list[Any],
    name: str,
    objIndex: int,
    eraIndex: int,
    selIndex: int,
    withSystematics: bool,
):
    bookDummyCalibration(dfs, name, objIndex + 10 * eraIndex, withSystematics)
    bookDummyScaleFactor_outline(dfs, name, objIndex + 10 * eraIndex, withSystematics)
    dfs.append(
        dfs[-1].Define(
            f"{name}_selected",
            f"""{name}_pt > {20.0 + selIndex + 10 * eraIndex} && abs({name}_eta) < 2.5 &&
                {name}_veryFancyIdWithLongName > 0.5 && {name}_baz > 0.5 && 
                abs({name}_foo) < ROOT::VecOps::Where({name}_anotherLongName > 0.0, 1.5, 0.5)""",
        )
    )
    bookSubselection(
        dfs,
        name,
        "selected",
        [
            "pt",
            "eta",
            "phi",
            "mass",
            "pdgId",
            "charge",
            "foo",
            "bar",
            "veryFancyIdWithLongName",
            "sf",
        ],
        True,
    )
    dfs.append(dfs[-1].Define(f"Good{name}_p4", f"makeP4(Good{name}_pt, Good{name}_eta, Good{name}_phi, Good{name}_mass)"))
    dfs.append(dfs[-1].Define(f"Good{name}_sf_total", f"prod_reduce(Good{name}_sf)"))
    # print(f"Booked dummy object selection for {name}: objIndex={objIndex}, eraIndex={eraIndex}, selIndex={selIndex}, withSystematics={withSystematics}. dfs length: {len(dfs)}")


def bookDummyObjectSelection_fetch(
    dfs: list[Any],
    name: str,
    objIndex: int,
    eraIndex: int,
    selIndex: int,
    withSystematics: bool,
):
    bookDummyCalibration(dfs, name, objIndex + 10 * eraIndex, withSystematics)
    bookDummyScaleFactor_fetch(dfs, name, objIndex, eraIndex, withSystematics)
    dfs.append(
        dfs[-1].Define(
            f"{name}_selected",
            f"""{name}_pt > {20.0 + selIndex + 10 * eraIndex} && abs({name}_eta) < 2.5 &&
                {name}_veryFancyIdWithLongName > 0.5 && {name}_baz > 0.5 && 
                abs({name}_foo) < ROOT::VecOps::Where({name}_anotherLongName > 0.0, 1.5, 0.5)""",
        )
    )
    bookSubselection_fetch(
        dfs,
        name,
        "selected",
        [
            "pt",
            "eta",
            "phi",
            "mass",
            "foo",
            "bar",
            "veryFancyIdWithLongName",
            "sf",
        ],
        [
            "pdgId",
            "charge",
        ],
        True,
    )
    dfs.append(dfs[-1].Define(f"Good{name}_p4", ROOT.makeP4, [f"Good{name}_pt", f"Good{name}_eta", f"Good{name}_phi", f"Good{name}_mass"]))
    dfs.append(dfs[-1].Define(f"Good{name}_sf_total", ROOT.prod_reduce, [f"Good{name}_sf"]))
    # print(f"Booked dummy object selection for {name}: objIndex={objIndex}, eraIndex={eraIndex}, selIndex={selIndex}, withSystematics={withSystematics}. dfs length: {len(dfs)}")


def bookDummySelection_part1_jit(dfs: list[Any], selIndex: int, eraIndex: int, withSystematics: bool) -> None:
    bookDummyObjectSelection(dfs, "Muon", 1, eraIndex, selIndex, withSystematics)
    bookDummyObjectSelection(dfs, "Electron", 2, eraIndex, selIndex, withSystematics)
    bookDummyObjectSelection(dfs, "Jet", 3, eraIndex, selIndex, withSystematics)
    bookDummyObjectSelection(dfs, "Photon", 4, eraIndex, selIndex, withSystematics)
    bookDummyObjectSelection(dfs, "Tau", 5, eraIndex, selIndex, withSystematics)
    # now let's do some more random but realistic operations
    dfs.append(
        dfs[-1].Define(
            "minMll",
            """auto minMll = std::numeric_limits<float>::max();
               for (size_t i = 0, n = GoodMuon_p4.size(); i < n; ++i) {
                  for (size_t j = i + 1; j < n; ++j) {
                     if (GoodMuon_charge[i] * GoodMuon_charge[j] >= 0) continue;
                     minMll = std::min<float>((GoodMuon_p4[i] + GoodMuon_p4[j]).M(), minMll);
                  }
               }
               return minMll;""",
        )
    )


def bookDummySelection_part1_outline(dfs: list[Any], selIndex: int, eraIndex: int, withSystematics: bool) -> None:
    bookDummyObjectSelection_outline(dfs, "Muon", 1, eraIndex, selIndex, withSystematics)
    bookDummyObjectSelection_outline(dfs, "Electron", 2, eraIndex, selIndex, withSystematics)
    bookDummyObjectSelection_outline(dfs, "Jet", 3, eraIndex, selIndex, withSystematics)
    bookDummyObjectSelection_outline(dfs, "Photon", 4, eraIndex, selIndex, withSystematics)
    bookDummyObjectSelection_outline(dfs, "Tau", 5, eraIndex, selIndex, withSystematics)
    # now let's do some more random but realistic operations
    dfs.append(dfs[-1].Define("minMll", "minMll_func(GoodMuon_p4, GoodMuon_charge)"))


def bookDummySelection_part1_fetch(dfs: list[Any], selIndex: int, eraIndex: int, withSystematics: bool) -> None:
    bookDummyObjectSelection_fetch(dfs, "Muon", 1, eraIndex, selIndex, withSystematics)
    bookDummyObjectSelection_fetch(dfs, "Electron", 2, eraIndex, selIndex, withSystematics)
    bookDummyObjectSelection_fetch(dfs, "Jet", 3, eraIndex, selIndex, withSystematics)
    bookDummyObjectSelection_fetch(dfs, "Photon", 4, eraIndex, selIndex, withSystematics)
    bookDummyObjectSelection_fetch(dfs, "Tau", 5, eraIndex, selIndex, withSystematics)
    # now let's do some more random but realistic operations
    dfs.append(dfs[-1].Define("minMll", ROOT.minMll_func, ["GoodMuon_p4", "GoodMuon_charge"]))


def bookDummySelection_part2(dfs: list[Any], selIndex: int) -> list[Any]:
    dfs.append(dfs[-1].Filter(f"minMll > 12.0 + {selIndex}", "cut_minMll"))
    dfs.append(dfs[-1].Filter(f"MET_pt > 30.0 + {selIndex}", "cut_MET_pt"))
    dfs.append(dfs[-1].Filter("nGoodMuon + nGoodElectron > 0", "cut_nGoodObjects"))
    dfs.append(dfs[-1].Filter(f"Sum(GoodJet_pt) > 100.0 + {selIndex}", "cut_SumGoodJet_pt"))
    dfs.append(
        dfs[-1].Define(
            "weight",
            "xsec * genWeight * GoodMuon_sf_total * GoodElectron_sf_total * GoodJet_sf_total * GoodPhoton_sf_total * GoodTau_sf_total",
        )
    )
    # print(f"Booked dummy selection {name} with selection index {selIndex}, era index {eraIndex}, systematics: {withSystematics}. dfs length: {len(dfs)}")
    return dfs


def bookDummySelection(dfs: list[Any], selIndex: int, eraIndex: int, withSystematics: bool) -> list[Any]:
    bookDummySelection_part1_jit(dfs, selIndex, eraIndex, withSystematics)
    return bookDummySelection_part2(dfs, selIndex)


def bookDummySelection_outline(dfs: list[Any], selIndex: int, eraIndex: int, withSystematics: bool) -> list[Any]:
    bookDummySelection_part1_outline(dfs, selIndex, eraIndex, withSystematics)
    return bookDummySelection_part2(dfs, selIndex)


def bookDummySelection_fetch(dfs: list[Any], selIndex: int, eraIndex: int, withSystematics: bool) -> list[Any]:
    bookDummySelection_part1_fetch(dfs, selIndex, eraIndex, withSystematics)
    return bookDummySelection_part2(dfs, selIndex)


def bookPlots(df: Any) -> list[Any]:
    results = []
    for name in ("Muon", "Electron", "Jet", "Photon", "Tau"):
        results.append(df.Hist(21, (-0.5, 20.5), f"nGood{name}", "weight"))
        results.append(df.Hist(50, (0.0, 250.0), f"Good{name}_pt", "weight"))
        results.append(df.Define(f"Good{name}_abseta", f"abs(Good{name}_eta)").Hist(50, (0.0, 5.0), f"Good{name}_abseta", "weight"))
        results.append(df.Hist(50, (-math.pi, math.pi), f"Good{name}_phi", "weight"))
        results.append(df.Hist(50, (0.0, 50.0), f"Good{name}_mass", "weight"))
    return results


if __name__ == "__main__":
    from argparse import ArgumentParser

    parser = ArgumentParser(description="Benchmark for ROOT RDataFrame physics analysis")
    parser.add_argument(
        "-s",
        "--selections",
        type=int,
        default=1,
        help="Number of selections to book per sample",
    )
    parser.add_argument("-n", "--samples", type=int, default=1, help="Number of samples to book")
    parser.add_argument("-e", "--eras", type=int, default=1, help="Number of eras to book")
    parser.add_argument(
        "-N",
        "--events",
        type=int,
        default=1000,
        help="Number of events to book per sample",
    )
    parser.add_argument(
        "-j",
        "--threads",
        type=int,
        default=0,
        help="Number of threads to use (0 for thread safety)",
    )
    parser.add_argument("-S", "--syst", action="store_true", help="Book systematics variations")
    parser.add_argument(
        "-v",
        "--verbose",
        action="count",
        default=0,
        help="Increase verbosity level (can be repeated)",
    )
    parser.add_argument(
        "-t",
        "--trees",
        action="store_true",
        help="Write out dummy trees for each sample",
    )
    parser.add_argument(
        "-1",
        "--existing-trees",
        action="store_true",
        help="Use existing dummy trees for each sample",
    )
    parser.add_argument("-o", "--out", type=str, help="Output directory for dummy trees", default=".")
    parser.add_argument(
        "-P",
        "--perf-fifo",
        dest="perfFifo",
        type=str,
        default=None,
        help="FIFO file to control perf measurement",
    )
    parser.add_argument("-p", "--no-run", dest="noRun", action="store_true", help="Do not run the analysis")
    parser.add_argument("-m", "--mode", dest="mode", type=str, default="jit", choices=["jit", "outline", "fetch"], help="Mode for booking selections")
    args = parser.parse_args()

    verbosityLevels = [
        ROOT.ROOT.ELogLevel.kWarning,
        ROOT.ROOT.ELogLevel.kInfo,
        ROOT.ROOT.ELogLevel.kDebug,
        ROOT.ROOT.ELogLevel.kDebug + 20,
    ]

    args.verbose = min(args.verbose, len(verbosityLevels) - 1)
    if args.threads == 0:
        ROOT.EnableThreadSafety()
    else:
        ROOT.EnableImplicitMT(args.threads)
    ROOT.gInterpreter.ProcessLine(".O3")
    ROOT.gInterpreter.Declare("#include <ROOT/RVec.hxx>")
    ROOT.gInterpreter.Declare("""
    float minMll_func(const ROOT::RVec<ROOT::Math::PtEtaPhiMVector>& p4s, const ROOT::RVec<int>& charges) {
            auto minMll = std::numeric_limits<float>::max();
            for (size_t i = 0, n = p4s.size(); i < n; ++i) {
               for (size_t j = i + 1; j < n; ++j) {
                  if (charges[i] * charges[j] >= 0) continue;
                  minMll = std::min<float>((p4s[i] + p4s[j]).M(), minMll);
               }
            }
            return minMll;
    }
    ROOT::RVecF dummy_SF(const ROOT::RVecF& pts, const ROOT::RVecF& etas, const ROOT::RVecF& phis, const int selIndex) {
        auto func = [selIndex](float pt, float eta, float phi) -> float {
            return 0.95 + 0.05 * (1 - std::exp(-pt / 100.0)) - 0.02 * std::abs(eta) + 0.01 * std::sin(phi) + 0.001 * selIndex;
        };
        return ROOT::VecOps::Map(pts, etas, phis, func);
    }
    ROOT::RVec<ROOT::RVecF> dummy_SF_vars(const ROOT::RVecF& pts, const ROOT::RVecF& etas, const ROOT::RVecF& phis, const int selIndex) {
            auto funcUp = [selIndex](float pt, float eta, float phi) -> float {
                return 0.98 + 0.05 * (1 - std::exp(-pt / 100.0)) - 0.02 * std::abs(eta) + 0.01 * std::sin(phi) + .002 * selIndex;
            };
            auto funcDown = [selIndex](float pt, float eta, float phi) -> float {
                return 0.92 + 0.05 * (1 - std::exp(-pt / 100.0)) - 0.02 * std::abs(eta) + 0.01 * std::sin(phi) - 0.001 * selIndex;
            };
        return ROOT::RVec<ROOT::RVecF>{ROOT::VecOps::Map(pts, etas, phis, funcUp), ROOT::VecOps::Map(pts, etas, phis, funcDown)};
    }
    float prod_reduce(const ROOT::RVecF& vec) { return ROOT::VecOps::Product(vec); }
    ROOT::RVec<ROOT::Math::PtEtaPhiMVector> makeP4(const ROOT::RVecF& pts, const ROOT::RVecF& etas, const ROOT::RVecF& phis, const ROOT::RVecF& masses) {
        return ROOT::VecOps::Construct<ROOT::Math::PtEtaPhiMVector>(pts, etas, phis, masses);
    }
    template<typename T>
    ROOT::VecOps::RVec<T> skim_rv(const ROOT::VecOps::RVec<T>& vec, const ROOT::RVecI& mask) {
        return vec[mask];
    }
    """)
    # this is awful but could be improved later
    for objIndex in range(1, 6):
        for eraIndex in range(args.eras):
            ROOT.gInterpreter.Declare(
                f"""
                ROOT::RVecF dummy_SF_{objIndex}_{eraIndex}(const ROOT::RVecF& pts, const ROOT::RVecF& etas, const ROOT::RVecF& phis) {{
                    return dummy_SF(pts, etas, phis, {objIndex + 10 * eraIndex});
                }}
                ROOT::RVec<ROOT::RVecF> dummy_SF_vars_{objIndex}_{eraIndex}(const ROOT::RVecF& pts, const ROOT::RVecF& etas, const ROOT::RVecF& phis) {{
                    return dummy_SF_vars(pts, etas, phis, {objIndex + 10 * eraIndex});
                }}
                """
            )
    print(
        f"Running with {args.selections} selections, {args.samples} samples ({args.eras} eras), {args.events} events, " + "and "
        f"{'thread safety' if args.threads == 0 else str(args.threads) + ' threads'}"
        + ", mode "
        + args.mode
        + (", with systematics" if args.syst else "")
        + (f", verbosity {args.verbose}" if args.verbose else "")
    )
    logSentry = ROOT.RLogScopedVerbosity(ROOT.Detail.RDF.RDFLogChannel(), verbosityLevels[args.verbose])
    t0 = time.perf_counter()
    allDfs, nanoDfs, allCounts = [], [], []
    selDfs = [[] for _ in range(args.samples)]
    allResults = []
    if args.existing_trees:
        print("Using existing dummy trees for each sample...")
        args.trees = True
    else:
        for sample in range(args.samples):
            allDfs.append(ROOT.RDataFrame(args.events))
            nanoDfs.append(bookDummyNano([allDfs[-1].Define("xsec", "1.0f")]))
            allCounts.append(nanoDfs[-1][-1].Count())
        if args.trees:
            print("Writing out dummy trees for each sample...")
            for sample in range(args.samples):
                nanoDfs[sample][-1].Snapshot("Events", f"{args.out}/dummy_{sample}.root")
            allDfs, nanoDfs, allCounts = [], [], []
    if args.perfFifo:
        print(f"Using FIFO {args.perfFifo} for controlling PERF...")
        with open(args.perfFifo, "w") as fifo:
            fifo.write("enable\n")
            fifo.flush()
    match args.mode:
        case "jit":
            bookerFunc = bookDummySelection
        case "outline":
            bookerFunc = bookDummySelection_outline
        case "fetch":
            bookerFunc = bookDummySelection_fetch
        case _:
            raise ValueError(f"Unknown mode: {args.mode}")
    t1 = time.perf_counter()
    # we only have serial booking for now in Python
    for sample in range(args.samples):
        if args.trees:
            allDfs.append(ROOT.RDataFrame("Events", f"{args.out}/dummy_{sample}.root"))
            allCounts.append(allDfs[-1].Count())
            df = allDfs[-1]
        else:
            df = nanoDfs[sample][-1]
        era = sample % args.eras
        for sel in range(args.selections):
            selDfs[sample].append(bookerFunc([df], sel, era, args.syst))
            allResults.extend(bookPlots(selDfs[sample][-1][-1]))
    if args.syst:
        allVariations = [ROOT.RDF.Experimental.VariationsFor(plot) for plot in allResults]
    t2 = time.perf_counter()
    if args.perfFifo:
        with open(args.perfFifo, "w") as fifo:
            fifo.write("disable\n")
            fifo.flush()
    # create and execute a dummy RDF to force a JIT
    ROOT.RDataFrame(1).Count().GetValue()
    t3 = time.perf_counter()
    if not args.noRun:
        ROOT.RDF.RunGraphs(allCounts)
    t4 = time.perf_counter()
    tcreate = (t1 - t0) * 1000.0
    tbook = (t2 - t1) * 1000.0
    tjit = (t3 - t2) * 1000.0
    trun = (t4 - t3) * 1000.0
    if not args.existing_trees:
        print(f"Time to create: {tcreate / 1000:7.4f} s ({tcreate / args.samples:7.2f} ms per sample)")
    print(f"Time to book  : {tbook / 1000:7.4f} s ({tbook / args.samples:7.2f} ms per sample, {tbook / (args.samples * args.selections):7.2f} ms per selection)")
    print(f"Time to JIT   : {tjit / 1000:7.4f} s ({tjit / args.samples:7.2f} ms per sample, {tjit / (args.samples * args.selections):7.2f} ms per selection)")
    if not args.noRun:
        print(f"Time to run   : {trun / 1000:7.4f} s ({trun / args.samples:7.2f} ms per sample, {trun / (args.samples * args.selections):7.2f} ms per selection)")
