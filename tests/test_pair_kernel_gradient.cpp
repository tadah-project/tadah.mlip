// SPDX-License-Identifier: LGPL-2.1-or-later
// test_pair_kernel_gradient.cpp
//
// The full-list kernel of pair_style tadah (a non-linear model:
// compute_2b_mb_full) computes, once per atom, the gradient of the atom's
// energy with respect to its descriptor (the model's egradient()), and the
// force of each pair as the contraction of that gradient with the pair's
// force descriptor; it does not call the model's per-pair force
// (fpredict()), which loops over every basis vector of a kernel.
//
// Every case runs `run 0` in an in-process LAMMPS (LammpsRunner) on 54
// atoms of bcc Ta at 3.30 A (3x3x3 cells), every atom moved by up to
// 0.05 A (displace_atoms, a fixed seed), with RADTABLES false and true (the
// line appended to the potential).
//
// The potentials (lammps/tests/tests_data/pots), fitted by tadah train to
// the data of the Quick Start page with its descriptors (D2_Blip5 with 20
// functions and a DM_Embed block of 5, 25 components, cutoff 5.3 A):
//   RBF    M_KRR Kern_RBF, sigma 6, 12 basis vectors, NORM true;
//   POLY   M_KRR Kern_Polynomial, d 2, gamma 0.5, c 1, 12 basis vectors;
//   POLY2  M_BLR BF_Polynomial2.
//
// It needs pair_style tadah, so a build without TADAH_ENABLE_SOLVERS skips it.

#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"

#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/registry.h>
#include <tadah/md/m_md_base.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/descriptors_calc.h>
#include <tadah/mlip/design_matrix/functions/dm_function_base.h>
#include <tadah/mlip/models/m_tadah_base.h>
#include <tadah/mlip/nn_finder.h>
#include <tadah/mlip/structure.h>
#include <tadah/models/dc_selector.h>
#include <tadah/solvers/runners.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <atom.h>
#include <compute.h>
#include <domain.h>
#include <force.h>
#include <input.h>
#include <modify.h>
#include <pair_tadah.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <unistd.h>

#ifdef TADAH_ENABLE_SOLVERS
namespace {

using LMPPtr = LammpsRunner::LMPPtr;

const std::string kPotsDir = TADAH_LAMMPS_POTS_DIR;

/* The potentials of the cases, by name. */
struct Pot {
  const char* name;
  const char* file;
};
const Pot kPots[] = {
    {"RBF", "ta_krr_rbf_embed.tadah"},
    {"POLY", "ta_krr_poly_embed.tadah"},
    {"POLY2", "ta_poly2_embed.tadah"},
};

std::string slurp(const std::string& path) {
  std::ifstream in(path);
  REQUIRE(in.good());
  std::ostringstream s;
  s << in.rdbuf();
  return s.str();
}

/* The potential @p p written to a file, with the line RADTABLES true when
 * @p tables; removed however the case ends. */
struct PotFile {
  std::string path;
  PotFile(const Pot& p, bool tables)
      : path("pair_kernel_gradient_" + std::to_string(::getpid()) + "_" +
             p.name + (tables ? "_tables" : "") + ".tadah") {
    std::ofstream(path) << slurp(kPotsDir + "/" + p.file)
                        << (tables ? "RADTABLES true\n" : "");
  }
  ~PotFile() { std::remove(path.c_str()); }
  PotFile(const PotFile&) = delete;
  PotFile& operator=(const PotFile&) = delete;
};

/* Executes one LAMMPS command, which must run. */
void ok(const LMPPtr& lmp, const std::string& line) {
  std::string what;
  try {
    lmp->input->one(line);
  } catch (const std::exception& e) {
    what = e.what();
  }
  INFO("LAMMPS: '" << line << "'");
  REQUIRE(what == "");
}

/* An instance with the cell of 54 atoms and `pair_coeff * * <pot> Ta`. */
LMPPtr make_cell(const std::string& pot) {
  LMPPtr lmp = LammpsRunner().create_instance(
      {"lmp", "-log", "none", "-screen", "none"});
  REQUIRE(lmp != nullptr);
  for (const char* line :
       {"newton on", "units metal", "atom_style atomic",
        "atom_modify map array sort 0 0.0", "boundary p p p",
        "lattice bcc 3.30", "region box block 0 3 0 3 0 3",
        "create_box 1 box", "create_atoms 1 box",
        "displace_atoms all random 0.05 0.05 0.05 4711 units box",
        "mass * 180.94788", "neighbor 1.0 bin", "pair_style tadah"})
    ok(lmp, line);
  ok(lmp, "pair_coeff * * " + pot + " Ta");
  return lmp;
}

tadah::LammpsTadah* potential_of(const LMPPtr& lmp, bool tables) {
  auto* pt = dynamic_cast<LAMMPS_NS::PairTadah*>(lmp->force->pair);
  REQUIRE(pt != nullptr);
  tadah::LammpsTadah* lt = pt->lammps_tadah();
  REQUIRE(lt != nullptr);
  // The full-list kernel runs: a non-linear model, no collapsed tables;
  // the radial tables as asked.
  REQUIRE_FALSE(lt->linear);
  REQUIRE_FALSE(lt->eam_fast);
  REQUIRE_FALSE(lt->dimer);
  REQUIRE(lt->d2_tab_on == tables);
  return lt;
}

/* The model of a potential, whose calls of the per-pair force (fpredict)
 * and of the gradient (egradient) it counts; every call goes to the model
 * it wraps. */
class CountingModel : public tadah::md::M_MD_Base {
 public:
  explicit CountingModel(const tadah::md::M_MD_Base& m) : m_(m) {
    norm = m.norm;
  }
  mutable long fcalls = 0;
  mutable long gcalls = 0;
  double epredict(const tadah::core::aed_type& aed) const override {
    return m_.epredict(aed);
  }
  double fpredict(const tadah::core::fd_type& fd,
                  const tadah::core::aed_type& aed, size_t k) const override {
    ++fcalls;
    return m_.fpredict(fd, aed, k);
  }
  tadah::core::force_type fpredict(
      const tadah::core::fd_type& fd,
      const tadah::core::aed_type& aed) const override {
    ++fcalls;
    return m_.fpredict(fd, aed);
  }
  void egradient(const tadah::core::aed_type& aed,
                 tadah::core::aed_type& grad) const override {
    ++gcalls;
    m_.egradient(aed, grad);
  }

 private:
  const tadah::md::M_MD_Base& m_;
};

/* Puts a CountingModel in place of the potential's model; the model is put
 * back however the case ends. */
struct CountingSwap {
  tadah::LammpsTadah* lt;
  std::unique_ptr<tadah::md::M_MD_Base> saved;
  CountingModel* counting;
  explicit CountingSwap(tadah::LammpsTadah* lt_)
      : lt(lt_), saved(std::move(lt_->model)) {
    auto c = std::make_unique<CountingModel>(*saved);
    counting = c.get();
    lt->model = std::move(c);
  }
  ~CountingSwap() { lt->model = std::move(saved); }
  CountingSwap(const CountingSwap&) = delete;
  CountingSwap& operator=(const CountingSwap&) = delete;
};

/* The weight of entry @p k of a checksum: 1 to 2, irregular in k. */
double weight(long k) {
  return 1.0 + static_cast<double>((k * 37) % 101) / 101.0;
}

/* One quantity of a run as a weighted sum over atoms (by atom ID) and
 * components, and the weighted sum of the absolute values (its scale). */
struct Sum {
  double value = 0.0;
  double scale = 0.0;
  void add(long k, double x) {
    value += weight(k) * x;
    scale += weight(k) * std::fabs(x);
  }
};

/* One `run 0`: its energy, per-atom energies, forces and per-atom virials
 * as weighted sums; the forces by atom ID, the pair virial (xx, yy, zz,
 * xy, xz, yz; eV) and the positions, cell edge and atom IDs of the cell. */
struct Run {
  Sum pe, e, f, v;
  double energy = 0.0;
  double virial[6] = {0, 0, 0, 0, 0, 0};
  double L = 0.0;
  std::vector<double> x, force;  // by atom ID - 1, three per atom
};

std::string num(double v) {
  std::ostringstream o;
  o << std::setprecision(17) << v;
  return o.str();
}

Run run_case(const Pot& p, bool tables) {
  const PotFile pot(p, tables);
  LMPPtr lmp = make_cell(pot.path);
  potential_of(lmp, tables);
  // The dump invokes the per-atom computes on the step of the run.
  const std::string dump =
      "pair_kernel_gradient_" + std::to_string(::getpid()) + ".dump";
  struct Remove {
    std::string p;
    ~Remove() { std::remove(p.c_str()); }
  } remove{dump};
  ok(lmp, "compute pea all pe/atom pair");
  ok(lmp, "compute sa all stress/atom NULL virial");
  ok(lmp, "dump d all custom 1 " + dump + " id c_pea c_sa[*]");
  ok(lmp, "run 0 post no");

  const auto* atom = lmp->atom;
  const auto* pea = lmp->modify->get_compute_by_id("pea");
  const auto* sa = lmp->modify->get_compute_by_id("sa");
  REQUIRE(pea != nullptr);
  REQUIRE(sa != nullptr);
  REQUIRE(atom->nlocal == 54);
  Run r;
  r.energy = lmp->force->pair->eng_vdwl;
  for (int k = 0; k < 6; ++k) r.virial[k] = lmp->force->pair->virial[k];
  r.L = lmp->domain->xprd;
  r.x.assign(3 * 54, 0.0);
  r.force.assign(3 * 54, 0.0);
  r.pe.add(0, r.energy);
  for (int i = 0; i < atom->nlocal; ++i) {
    const long t = atom->tag[i];
    r.e.add(t, pea->vector_atom[i]);
    for (int k = 0; k < 3; ++k) {
      r.f.add(3 * t + k, atom->f[i][k]);
      r.x[3 * (t - 1) + k] = atom->x[i][k];
      r.force[3 * (t - 1) + k] = atom->f[i][k];
    }
    for (int k = 0; k < 6; ++k) r.v.add(6 * t + k, sa->array_atom[i][k]);
  }
  return r;
}

/* The weighted sums of `run_case` for the kernel that called the model's
 * per-pair force for every pair (before the fix). */
struct Reference {
  const char* name;
  double pe, e, f, v;
};

const Reference kReference[] = {
    {"RBF", -335.30578079884106, -501.14037519019143, 29.01104703744388,
     -44893352984.396172},
    {"RBF tables", -335.30578079883844, -501.14037519018723,
     29.011047037547868, -44893352984.3806},
    {"POLY", -437.09283002086096, -655.73748987213094,
     -0.048098471857824732, 19439681.827689812},
    {"POLY tables", -437.09283002086102, -655.73748987213082,
     -0.048098471878191718, 19439681.827890027},
    {"POLY2", -436.90934413718196, -655.45808096548024,
     -0.06670417338500767, -33689792.801112443},
    {"POLY2 tables", -436.90934413718196, -655.45808096548035,
     -0.066704173395824573, -33689792.800602391},
};

const Reference& reference(const std::string& name) {
  for (const auto& r : kReference)
    if (name == r.name) return r;
  FAIL("no reference for " << name);
  return kReference[0];
}

/* @p got equals @p want to 1e-13 of the quantity's scale. */
bool same(const Sum& got, double want) {
  return std::fabs(got.value - want) <= 1e-13 * got.scale;
}

/* The energy, forces and stress of the cell of @p r as `tadah predict -F
 * -S` computes them with the potential @p p. */
tadah::mlip::Structure predict(const Pot& p, const Run& r) {
  using namespace tadah::core;
  using namespace tadah::mlip;
  Context ctx = parse_potential_file(kPotsDir + "/" + p.file);
  for (const char* key : {"FORCE", "STRESS"}) {
    ctx.remove(key);
    ctx.add(key, "true");
  }
  tadah::models::DC_Selector dcs(ctx);
  DescriptorsCalc<> dc(ctx, *dcs.d2b, *dcs.dmb, *dcs.c2b, *dcs.cmb);
  std::unique_ptr<DM_Function_Base> fb(
      factory<DM_Function_Base, const Context&>(
          ctx.get<std::string>("MODEL", 1), ctx));
  std::unique_ptr<M_Tadah_Base> model(
      factory<M_Tadah_Base, DM_Function_Base&, Context&>(
          ctx.get<std::string>("MODEL", 0), *fb, ctx));
  const Element Ta = PeriodicTable::find_by_symbol("Ta");
  Structure st;
  st.cell.load(r.L, 0.0, 0.0, 0.0, r.L, 0.0, 0.0, 0.0, r.L);
  for (int a = 0; a < 54; ++a)
    st.add_atom(Atom(Ta, r.x[3 * a], r.x[3 * a + 1], r.x[3 * a + 2], 0, 0, 0));
  NNFinder().calc(st, ctx);
  return model->predict(ctx, st, dc);
}

}  // namespace
#endif

/* Pins: in one force call of the full-list kernel, on the RBF, POLY and
 * POLY2 potentials with RADTABLES false and true, the model's per-pair
 * force is called zero times and its gradient once per atom (54).
 * Before the fix: the per-pair force was called for every pair of the
 * full neighbour list within the cutoff, and the gradient never. */
TEST_CASE("pair_style tadah: the full-list kernel computes one gradient per "
          "atom and no per-pair force of the model",
          "[pair_style][lammps][speed]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  tadah::core::PeriodicTable::initialize();
  for (const Pot& p : kPots)
    for (bool tables : {false, true}) {
      const PotFile pot(p, tables);
      LMPPtr lmp = make_cell(pot.path);
      tadah::LammpsTadah* lt = potential_of(lmp, tables);
      CountingSwap swap(lt);
      ok(lmp, "run 0 post no");
      INFO(p.name << (tables ? " tables" : "") << ": per-pair force calls "
           << swap.counting->fcalls << ", gradient calls "
           << swap.counting->gcalls);
      CHECK(swap.counting->fcalls == 0);
      CHECK(swap.counting->gcalls == 54);
    }
#endif
}

/* Pins: the energy, the per-atom energies, the forces and the per-atom
 * virials of the RBF, POLY and POLY2 potentials, RADTABLES false and true,
 * as weighted sums over the atoms, equal those of the kernel that called
 * the model's per-pair force for each pair, to 1e-13 of each sum's scale
 * (the two sum the same terms in another order); and they agree with
 * `tadah predict` on the same cell: the energy to 1e-8 eV, every force
 * component to 1e-8 eV/A and every component of the virial, -V times the
 * predicted stress, to 1e-9 V eV/A^3 (V = 970.299 A^3), the tolerances of
 * the comparison of the page LAMMPS; with RADTABLES true, the two-body
 * descriptor from tables that agree with it to 1e-9 relative, the same
 * tolerances hold.
 * Before the fix: passes as well (a pin: the gradient gives the forces of
 * the per-pair force to round-off). */
TEST_CASE("pair_style tadah: the full-list kernel gives the energies, forces "
          "and virials of the per-pair force and of tadah predict",
          "[pair_style][lammps]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  tadah::core::PeriodicTable::initialize();
  for (const Pot& p : kPots)
    for (bool tables : {false, true}) {
      const std::string name = std::string(p.name) + (tables ? " tables" : "");
      DYNAMIC_SECTION(name) {
        const Run r = run_case(p, tables);
        const Reference& ref = reference(name);
        INFO(name << ": {\"" << name << "\", " << num(r.pe.value) << ", "
                  << num(r.e.value) << ", " << num(r.f.value) << ", "
                  << num(r.v.value) << "}");
        CHECK(same(r.pe, ref.pe));
        CHECK(same(r.e, ref.e));
        CHECK(same(r.f, ref.f));
        CHECK(same(r.v, ref.v));

        const tadah::mlip::Structure pred = predict(p, r);
        REQUIRE(pred.natoms() == 54);
        const double V = r.L * r.L * r.L;
        double df = 0.0, fmax = 0.0;
        for (int a = 0; a < 54; ++a)
          for (int k = 0; k < 3; ++k) {
            df = std::max(df, std::fabs(r.force[3 * a + k] -
                                        pred.atoms[a].force(k)));
            fmax = std::max(fmax, std::fabs(pred.atoms[a].force(k)));
          }
        const int vi[6][2] = {{0, 0}, {1, 1}, {2, 2}, {0, 1}, {0, 2}, {1, 2}};
        double dv = 0.0, vmax = 0.0;
        for (int k = 0; k < 6; ++k) {
          const double want = -V * pred.stress(vi[k][0], vi[k][1]);
          dv = std::max(dv, std::fabs(r.virial[k] - want));
          vmax = std::max(vmax, std::fabs(want));
        }
        INFO("energy " << num(r.energy) << " eV, predicted "
             << num(pred.energy) << "; largest force difference " << df
             << " eV/A (largest force " << fmax << "); largest virial "
             << "difference " << dv << " eV (largest " << vmax << ")");
        CHECK(std::fabs(r.energy - pred.energy) < 1e-8);
        CHECK(df < 1e-8);
        CHECK(dv < 1e-9 * V);
        // The atoms feel forces and the cell a stress.
        CHECK(fmax > 0.1);
        CHECK(vmax > 1e-3 * V);
      }
    }
#endif
}
