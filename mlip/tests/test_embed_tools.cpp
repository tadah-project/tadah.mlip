// SPDX-License-Identifier: LGPL-2.1-or-later
#include "catch2/catch.hpp"
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/engines/analysis_bfunc_engine.h>
#include <tadah/mlip/task.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/descriptors/basis_dispatch.h>
#include <tadah/models/descriptors/dm/embed_kernel.h>
#include <iomanip>
#include <iterator>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unistd.h>

using namespace tadah;
namespace {
unsigned long &counter(){static unsigned long n=0;return n;}
struct Temp {
  std::filesystem::path old=std::filesystem::current_path(),dir;
  Temp():dir(std::filesystem::temp_directory_path()/
    ("tadah-embed-tools-"+std::to_string(::getpid())+"_"+std::to_string(counter()++))) {
    std::filesystem::create_directories(dir);std::filesystem::current_path(dir);
    core::PeriodicTable::initialize();
  }
  ~Temp(){std::filesystem::current_path(old);std::error_code e;std::filesystem::remove_all(dir,e);}
};
core::Context potential() {
  std::istringstream in(
    "POTENTIAL_FORMAT 1\n"
    "ATOM Ta\nWATOM 1\nVERBOSE 0\nINIT2B false\nINITMB true\nBIAS false\n"
    "MODEL M_BLR BF_Linear\nNORM false\nWEIGHTS 1 2 3\n"
    "DESCRIPTOR ta DM_Embed\nPAIRS Ta Ta\nDENSITY\nBASIS WendlandC2\n"
    "FORM NONNEG\nCENTRES 1 2\nWIDTHS 0.5 0.75\nAMPLITUDES 0.4 0.2\n"
    "CUTOFF\nTYPE Cut_Poly\nRADIUS 6\nENDCUTOFF\nENDDENSITY\n"
    "EMBEDDING\nBASIS Gaussian\nCENTRES 0 0.5 1\nWIDTHS 0.5 0.75 1\n"
    "REFERENCE ZERO\nENVELOPE\nTYPE Smoothstep4\nCUTOFF 2\nENDENVELOPE\n"
    "ENDEMBEDDING\nENDDESCRIPTOR\n");
  return core::CoreUserConfigParser().parse(in);
}
}
TEST_CASE("DM_Embed basis analysis selects the embedding component", "[unified-dm][analysis]") {
  Temp temp;auto c=potential();
  c.add("TYPE","MB EMBEDDING");c.add("RANGE","0 3 31");c.add("OUTFILE","basis.dat");
  mlip::Task task("analysis.bfunc",c);mlip::engines::AnalysisBfuncEngine engine;
  REQUIRE(engine.run(task)==0);
  std::ifstream f("basis.dat");double q,v;std::size_t count=0;
  while(f>>q>>v)++count;
  REQUIRE(count==3*31);
}
TEST_CASE("Knot basis analysis accepts absent scales mixed degrees and cutoff product rule", "[unified-dm][analysis][legacy]") {
  Temp temp;core::Context c;
  c.add("ATOM","Ta");c.add("VERBOSE",0);c.add("INITMB",false);c.add("INIT2B",true);
  c.add("TYPE2B","D2_Knot5 2 2 Ta Ta");c.add("CGRID2B","3 4");c.add("KDEG2B","3 5");
  c.add("RCTYPE2B","Cut_Poly");c.add("RCUT2B",6);c.add("TYPE","2B");
  c.add("RANGE","2 2.5 2");c.add("DERIVATIVE",true);c.add("RESCALE",true);c.add("NUMERIC",17);
  c.add("OUTFILE","knot.dat");mlip::Task task("analysis.bfunc",c);
  REQUIRE(mlip::engines::AnalysisBfuncEngine().run(task)==0);
  double radius=6;models::Cut_Poly cutoff(radius);std::ifstream in("knot.dat");
  for(int degree:{3,5})for(double x:{2.0,2.5}) {
    const double centre=degree==3?3:4,t=centre-x;
    double q,v;REQUIRE(bool(in>>q>>v));REQUIRE(q==x);
    REQUIRE(v==Approx(-degree*std::pow(t,degree-1)*cutoff.calc(x)+std::pow(t,degree)*cutoff.calc_prime(x)).margin(1e-12));
  }
}

// ---- analysis bfunc: Y appends the cutoff, --rescale tapers ---------------

namespace {
// One curve block as analysis bfunc writes it: `q value` per point in the
// fixed format of NUMERIC digits, then a blank line.
std::string bfunc_block(const std::vector<double> &q,
                        const std::vector<double> &v, int numeric) {
  std::ostringstream o;
  for (std::size_t i = 0; i < q.size(); ++i)
    o << std::fixed << std::setprecision(numeric) << std::setw(numeric + 5)
      << q[i] << "    " << std::setw(numeric + 5) << v[i] << std::endl;
  o << std::endl;
  return o.str();
}
std::string slurp_file(const std::string &path) {
  std::ifstream in(path);
  return std::string((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
}
// A legacy DM_REAM potential (Blip, one density function at 2 of eta 2,
// Cut_Poly at 5).
core::Context ream_potential() {
  core::Context c;
  c.add("ATOM","Ta");c.add("VERBOSE",0);c.add("INIT2B",false);c.add("INITMB",true);
  c.add("TYPEMB","DM_REAM 0 1 1 1 2 2 0 0 Ta Ta");c.add("RHOFORM","SIGNED");c.add("EMBF0","FREE");
  c.add("CGRIDMB",2);c.add("SGRIDMB",2);c.add("AMPGRIDMB",0.3);
  c.add("CEMBFUNC","0 1");c.add("SEMBFUNC","2 2");c.add("RCUTMB",5);c.add("RCTYPEMB","Cut_Poly");
  return c;
}
// The analysis bfunc task of potential `c` with these options.
mlip::Task bfunc_task(core::Context c, const std::string &type, bool rescale,
                      bool derivative) {
  c.add("TYPE",type);c.add("RANGE","2.2 2.8 3");c.add("NUMERIC",6);
  c.add("RESCALE",rescale);c.add("DERIVATIVE",derivative);c.add("OUTFILE","basis.dat");
  return mlip::Task("analysis.bfunc",c);
}
std::string run_bfunc(core::Context c, const std::string &type, bool rescale,
                      bool derivative) {
  auto task=bfunc_task(std::move(c),type,rescale,derivative);
  REQUIRE(mlip::engines::AnalysisBfuncEngine().run(task)==0);
  return slurp_file("basis.dat");
}
}  // namespace

/* Pins: analysis bfunc --type MB Y of a legacy DM_REAM density prints the
 * bare basis, then a block with the cutoff function (its derivative under
 * --derivative), and --rescale tapers the basis by the cutoff (product rule
 * under --derivative): the meaning of Y and --rescale for 2B, in the fixed
 * NUMERIC format of the 2B curves. Before the fix Y tapered the basis like
 * --rescale, the cutoff block was gone, and the numbers were printed in
 * another format (no setw/fixed, two blank lines between functions). */
TEST_CASE("Basis analysis of a DM_REAM density keeps the meaning of Y and --rescale",
          "[unified-dm][analysis][legacy]") {
  Temp temp;
  const std::vector<double> q{2.2,2.5,2.8};
  double radius=5;models::Cut_Poly fc(radius);
  std::vector<double> g,dg,c,dc,tapered,dtapered;
  for(double x:q) {
    g.push_back(models::radial_value_bare(models::BasisKind::Blip,x,2,2,5));
    dg.push_back(models::radial_deriv_bare(models::BasisKind::Blip,x,2,2,5));
    c.push_back(fc.calc(x));dc.push_back(fc.calc_prime(x));
    tapered.push_back(g.back()*c.back());
    dtapered.push_back(dg.back()*c.back()+g.back()*dc.back());
  }
  REQUIRE(run_bfunc(ream_potential(),"MB Y",false,false)==
          bfunc_block(q,g,6)+bfunc_block(q,c,6)+"\n");
  REQUIRE(run_bfunc(ream_potential(),"MB Y",false,true)==
          bfunc_block(q,dg,6)+bfunc_block(q,dc,6)+"\n");
  REQUIRE(run_bfunc(ream_potential(),"MB N",true,false)==bfunc_block(q,tapered,6)+"\n");
  REQUIRE(run_bfunc(ream_potential(),"MB N",true,true)==bfunc_block(q,dtapered,6)+"\n");
}

/* Pins: for a DM_Embed density, --type MB Y prints the bare density
 * functions and then the component's spatial cutoff, MB DENSITY with
 * --rescale the tapered functions, and MB EMBEDDING with --rescale is
 * refused: the embedding has no spatial cutoff to taper with. Before the
 * fix Y tapered the density functions (no cutoff block) and --rescale was
 * ignored for the embedding. */
TEST_CASE("DM_Embed basis analysis reads Y and --rescale as for radial curves",
          "[unified-dm][analysis]") {
  Temp temp;
  const auto spec=models::embed_specs(potential()).at(0);
  models::EmbedEvaluator evaluator(spec);
  const std::vector<double> q{2.2,2.5,2.8};
  double radius=spec.radius;models::Cut_Poly fc(radius);
  std::string bare,tapered;
  for(std::size_t i=0;i<spec.density.centres.size();++i) {
    std::vector<double> b,t;
    for(double x:q) {
      b.push_back(evaluator.density_atom(i,x).value);
      t.push_back(evaluator.density(x,'a',i).value);
    }
    bare+=bfunc_block(q,b,6);tapered+=bfunc_block(q,t,6);
  }
  std::vector<double> c;for(double x:q)c.push_back(fc.calc(x));
  REQUIRE(run_bfunc(potential(),"MB Y",false,false)==bare+bfunc_block(q,c,6)+"\n");
  REQUIRE(run_bfunc(potential(),"MB DENSITY",true,false)==tapered+"\n");
  auto embedding=bfunc_task(potential(),"MB EMBEDDING",true,false);
  REQUIRE_THROWS_WITH(mlip::engines::AnalysisBfuncEngine().run(embedding),
                      Catch::Contains("--rescale") && Catch::Contains("embedding"));
}
