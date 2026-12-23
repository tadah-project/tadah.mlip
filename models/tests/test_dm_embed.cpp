// SPDX-License-Identifier: LGPL-2.1-or-later
#include "catch2/catch.hpp"
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/descriptors/d_basis_functions.h>
#include <tadah/models/descriptors/dm/dm_embed.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/eam/pot_curve_edit.h>
#include <algorithm>
#include <limits>
#include <memory>
#include <sstream>

using namespace tadah::core;
using namespace tadah::models;
namespace {
Context embed_config(std::string density = "Blip5", std::string embedding = "Gaussian",
                     std::string form = "NONNEG", std::string cutoff = "Cut_Poly",
                     std::string envelope = "OFF", bool widths = false) {
  PeriodicTable::initialize();
  const bool dk = density == "Knot5", ek = embedding == "Knot5";
  std::string text = "VERBOSE 0\nINIT2B false\nINITMB true\nATOM Ta\n"
      "MODEL M_BLR BF_Linear\nDESCRIPTOR ta DM_Embed\nPAIRS Ta Ta\n"
      "DENSITY\nBASIS " + density + "\nFORM " + form + "\nCENTRES 1 2\n" +
      (dk ? "DEGREES 3 5\n" : widths ? "WIDTHS 0.5 0.5\n" : "ETA 2 2\n") +
      "AMPLITUDES 0.4 0.2\nCUTOFF\nTYPE " + cutoff +
      "\nRADIUS 6\nENDCUTOFF\nENDDENSITY\nEMBEDDING\nBASIS " + embedding +
      "\nCENTRES 0 0.5 1\n" + (ek ? "DEGREES 5 3 5\n" :
      widths ? "WIDTHS 0.5 0.5 0.5\n" : "ETA 2 2 2\n") +
      "REFERENCE ZERO\nENVELOPE\nTYPE " + envelope + "\n" +
      (envelope == "OFF" ? "" : "CUTOFF 2\n") +
      "ENDENVELOPE\nENDEMBEDDING\nENDDESCRIPTOR\n";
  std::istringstream in(text);
  return CoreUserConfigParser().parse(in);
}
double energy(DM_Base &d, double r) {
  rho_type rho; d.init_rhoi(rho);
  d.calc_rho(73,73,r,r*r,Vec3d(r,0,0),rho);
  aed_type a(d.size()); a.set_zero(); d.calc_aed(rho,a);
  double e=0; for(std::size_t i=0;i<d.size();++i) e+=(i+1)*a(i);
  return e;
}
}

TEST_CASE("DM_Embed constructs through the descriptor selector", "[unified-dm]") {
  auto c = embed_config();
  DC_Selector s(c);
  REQUIRE(s.dmb->label() == "DM_Embed");
  REQUIRE(s.dmb->size() == 3);
  REQUIRE(s.dmb->eam_form());
  REQUIRE(s.dmb->get_rcut() == 6.0);
  rho_type rho; s.dmb->init_rhoi(rho);
  aed_type a(3); a.set_zero(); s.dmb->calc_aed(rho,a);
  for(std::size_t m=0;m<3;++m) REQUIRE(a(m) == 0.0);
}

TEST_CASE("DM_Embed independently selects density embedding cutoff and envelope",
          "[unified-dm][matrix]") {
  const std::vector<std::string> families{
    "Blip","Blip5","Gaussian","Knot5","WendlandC2","WendlandC4"};
  for(const auto &d:families) for(const auto &e:families)
    for(const auto &cut:{"Cut_Cos","Cut_CosS","Cut_Poly","Cut_Poly7","Cut_PolyS","Cut_Tanh","Cut_PT","NONE"})
      for(const auto &env:{"OFF","SinInv","Smoothstep2","Smoothstep4"}) {
        CAPTURE(d,e,cut,env);
        auto c=embed_config(d,e,"NONNEG",cut,env);
        if(d=="Gaussian" && std::string(cut)=="NONE") {
          REQUIRE_THROWS(DC_Selector(c)); continue;
        }
        DC_Selector s(c);
        const double r=1.37,h=1e-5;
        const double fd=(energy(*s.dmb,r+h)-energy(*s.dmb,r-h))/(2*h);
        rho_type rho; s.dmb->init_rhoi(rho);
        s.dmb->calc_rho(73,73,r,r*r,Vec3d(r,0,0),rho);
        aed_type a(3); a.set_zero(); s.dmb->calc_aed(rho,a);
        fd_type f(3); f.set_zero();
        s.dmb->calc_dXijdri(73,73,r,r*r,Vec3d(r,0,0),rho,f);
        double value=0; for(std::size_t m=0;m<3;++m) value+=(m+1)*f(m,0);
        REQUIRE(value == Approx(fd).margin(2e-7));
        t_type weights(3);double expected=0,expected_prime=0;
        for(std::size_t m=0;m<3;++m) {weights(m)=m+1;expected+=(m+1)*a(m);expected_prime+=(m+1)*rho(1+m);}
        double collapsed,prime;s.dmb->eam_embed(weights,rho(0),collapsed,prime);
        REQUIRE(collapsed==Approx(expected).margin(1e-13));REQUIRE(prime==Approx(expected_prime).margin(1e-13));
      }
}

TEST_CASE("DM_Embed force buffers are additive and an invalid component is refused",
          "[unified-dm]") {
  auto c=embed_config(); DC_Selector s(c);
  const double before=energy(*s.dmb,1.3);
  auto bad=c;
  auto blocks=bad.blocks();
  for(auto &line:blocks[0].lines) if(line.find("AMPLITUDES")!=std::string::npos)
    line="AMPLITUDES -1 1";
  bad.replace_blocks(blocks);
  // The constructor refuses the invalid component.
  REQUIRE_THROWS(DC_Selector(bad));
  REQUIRE(energy(*s.dmb,1.3) == before);
  rho_type rho; s.dmb->init_rhoi(rho);
  s.dmb->calc_rho(73,73,1.3,1.69,Vec3d(1.3,0,0),rho);
  aed_type a(3); a.set_zero(); s.dmb->calc_aed(rho,a);
  fd_type f(3),g(3); f.set_zero(); g.set_zero();
  s.dmb->calc_dXijdri(73,73,1.3,1.69,Vec3d(1.3,0,0),rho,f);
  for(std::size_t m=0;m<3;++m) g(m,0)=7;
  s.dmb->calc_dXijdri(73,73,1.3,1.69,Vec3d(1.3,0,0),rho,g);
  for(std::size_t m=0;m<3;++m) REQUIRE(g(m,0)==Approx(7+f(m,0)));
}

TEST_CASE("DM_Embed Wendland values derivatives and integrated tails have independent rational references",
          "[unified-dm][reference]") {
  for(bool c4:{false,true}) {
    auto c=embed_config(c4?"WendlandC4":"WendlandC2",c4?"WendlandC4":"WendlandC2","MONOTONE","NONE");
    auto spec=embed_specs(c).at(0); EmbedEvaluator e(spec);
    const auto g=e.embedding(0,0.25);
    // x = eta*q = 1/2. Independently expanded/differentiated polynomials.
    REQUIRE(g.value==Approx((c4?83.0/768:3.0/16)-1));
    REQUIRE(g.deriv==Approx(2*(c4?-49.0/48:-5.0/4)));
    REQUIRE(g.second==Approx(4*(c4?161.0/24:5.0)));
    const auto tail=e.density(1.25,'a',0);
    REQUIRE(tail.value==Approx(c4?125.0/8192:1.0/32));
    REQUIRE(tail.deriv==Approx(c4?-747.0/2048:-9.0/16));
    REQUIRE(e.density(0,'a',0).value==1);
    REQUIRE(e.density(3,'a',0).value==0);
  }
}

TEST_CASE("DM_Embed named derivatives include width Jacobians zero references and force chains",
          "[unified-dm][derivatives]") {
  for(const auto &family:{"Blip","Blip5","Gaussian","Knot5","WendlandC2","WendlandC4"})
    for(const auto &env:{"OFF","SinInv","Smoothstep2","Smoothstep4"})
    for(const auto &form:{"NONNEG","MONOTONE"}) {
      if(std::string(family)=="Knot5" && std::string(form)=="MONOTONE")continue;
      auto c=embed_config(family,family,form,"Cut_Poly",env,true);
      DC_Selector s(c); const double r=1.37,h=2e-6;
      for(const auto &binding:embed_bindings(c)) {
        CAPTURE(family,env,binding.path);
        const std::size_t index=binding.path.find(".EMBEDDING.")!=std::string::npos && binding.values.size()>1?1:0;
        const int pos=static_cast<int>(index+1);
        auto plus=c,minus=c;
        binding.write(plus,index,binding.values[index]+h);
        binding.write(minus,index,binding.values[index]-h);
        DC_Selector p(plus),m(minus);
        const double fd=(energy(*p.dmb,r)-energy(*m.dmb,r))/(2*h);
        rho_type rho,drho; s.dmb->init_rhoi(rho); s.dmb->init_rhoi(drho);
        s.dmb->calc_rho(73,73,r,r*r,Vec3d(r,0,0),rho);
        aed_type a(3),da(3); a.set_zero(); da.set_zero(); s.dmb->calc_aed(rho,a);
        REQUIRE(s.dmb->calc_drhoi_dtheta(binding.path,pos,73,73,r,r*r,Vec3d(r,0,0),drho));
        REQUIRE(s.dmb->calc_daed_dtheta(binding.path,pos,rho,drho,da));
        double value=0; for(std::size_t j=0;j<3;++j) value+=(j+1)*da(j);
        REQUIRE(value==Approx(fd).margin(3e-7));
        auto force=[&](DM_Base &d) {
          rho_type pr; d.init_rhoi(pr); d.calc_rho(73,73,r,r*r,Vec3d(r,0,0),pr);
          aed_type pa(3); pa.set_zero(); d.calc_aed(pr,pa);
          fd_type pf(3); pf.set_zero(); d.calc_dXijdri(73,73,r,r*r,Vec3d(r,0,0),pr,pf);
          double out=0; for(std::size_t j=0;j<3;++j) out+=(j+1)*pf(j,0); return out;
        };
        fd_type df(3); df.set_zero();
        REQUIRE(s.dmb->calc_dXijdri_dtheta(binding.path,pos,73,73,r,r*r,Vec3d(r,0,0),rho,drho,df));
        value=0; for(std::size_t j=0;j<3;++j) value+=(j+1)*df(j,0);
        REQUIRE(value==Approx((force(*p.dmb)-force(*m.dmb))/(2*h)).margin(3e-7));
      }
    }
}

TEST_CASE("DM_Embed rejects inactive fields and unsafe supports without numerical heuristics",
          "[unified-dm][validation]") {
  auto good=embed_config();
  for(const auto &replacement:{
      "ETA 2 2\nWIDTHS 0.5 0.5", "ETA 2 2\nETA 2 2", "ETA 0 2",
      "ETA nan 2", "ETA 2", "BASIS Blip5\nBASIS Blip", "UNKNOWN 1"}) {
    auto c=good; auto b=c.blocks();
    for(auto &line:b[0].lines) if(line=="ETA 2 2") {line=replacement;break;}
    // Inserted lines must remain separate structured records, as a parser
    // would capture them.
    std::ostringstream text;
    for(const auto &line:b[0].lines) text<<line<<'\n';
    std::istringstream input(text.str());
    auto bad=CoreUserConfigParser().parse(input);
    REQUIRE_THROWS(DC_Selector(bad));
  }
  auto g=embed_config("Gaussian","Blip","NONNEG","NONE");
  REQUIRE_THROWS(DC_Selector(g));
  auto b=embed_config("Blip5","Blip","NONNEG","NONE");
  auto blocks=b.blocks();
  for(auto &line:blocks[0].lines) if(line=="CENTRES 1 2") line="CENTRES 6 7";
  b.replace_blocks(blocks); REQUIRE_THROWS(DC_Selector(b));
}

TEST_CASE("DM_Embed widths round trip exactly at every NUMERIC precision",
          "[unified-dm][persistence]") {
  auto c=embed_config("Gaussian","Gaussian","NONNEG","Cut_Poly","OFF",true);
  auto binding=embed_binding(c,"ta.embedding.widths");
  const double w=std::nextafter(0.12345678901234567,1.0);
  binding.write(c,0,w); DC_Selector original(c);
  for(int precision:{3,12,17,18}) {
    std::ostringstream text; c.write_potential(text,precision);
    std::istringstream in(text.str()); auto copy=CoreUserConfigParser().parse(in);
    REQUIRE(embed_binding(copy,"ta.embedding.widths").values[0]==w);
    DC_Selector loaded(copy);
    REQUIRE(energy(*original.dmb,1.27)==energy(*loaded.dmb,1.27));
  }
}

TEST_CASE("DM_Embed blocks compose in declaration order and require unique references",
          "[unified-dm][composition]") {
  auto a=embed_config("Gaussian","Blip5");
  auto b=embed_config("WendlandC2","Gaussian");
  auto second=embed_specs(b).at(0); second.id="tb";
  a.append_block(embed_block(second));
  DC_Selector combined(a);
  REQUIRE(combined.dmb->size()==6);
  rho_type rho; combined.dmb->init_rhoi(rho);
  // Each block: its density, its 3 derivatives and the range of the
  // functions whose support contains the density.
  REQUIRE(rho.size()==12);
  combined.dmb->calc_rho(73,73,1.37,1.37*1.37,Vec3d(1.37,0,0),rho);
  aed_type all(6);all.set_zero();combined.dmb->calc_aed(rho,all);
  for(std::size_t i=0;i<2;++i) {
    auto one=a; auto spec=embed_specs(a)[i]; one.replace_blocks({embed_block(spec)});
    one.remove("TYPEMB"); DC_Selector single(one);
    rho_type r;single.dmb->init_rhoi(r);
    single.dmb->calc_rho(73,73,1.37,1.37*1.37,Vec3d(1.37,0,0),r);
    aed_type e(3);e.set_zero();single.dmb->calc_aed(r,e);
    for(std::size_t m=0;m<3;++m) REQUIRE(all(3*i+m)==e(m));
  }
  for(const auto &refs:{"@ta", "@ta @ta", "@ta @missing", "@tb @ta @tb"}) {
    auto bad=a;bad.remove("TYPEMB");bad.add("TYPEMB",refs);
    REQUIRE_THROWS(DC_Selector(bad));
  }
}

TEST_CASE("Compact basis metadata uses inverse distance units", "[unified-dm][metadata]") {
  for(const auto &label:{"D2_Blip","D2_Blip5","DM_Blip","DM_REAM"}) {
    std::unique_ptr<D_Base> d(factory<D_Base>(label));
    auto meta=d->meta();REQUIRE(meta.has_value());
    bool checked=false;
    for(const auto &p:meta->params)if(p.key=="SGRID2B" || p.key=="SGRIDMB") {
      CAPTURE(label,p.key);REQUIRE(p.units=="Å^-1");checked=true;
    }
    REQUIRE(checked);
  }
}

TEST_CASE("DM_Embed composes with legacy terms in explicit order and an invalid component is refused", "[unified-dm][composition]") {
  auto fresh=embed_config("Gaussian","Blip5");auto spec=embed_specs(fresh).at(0);
  auto legacy=fresh;legacy.replace_blocks({});legacy.set_component_cutoffs({});legacy.remove("TYPEMB");
  legacy.add("TYPEMB","DM_REAM 0 1 1 1 2 2 0 0 Ta Ta");legacy.add("RHOFORM","SIGNED");legacy.add("EMBF0","FREE");
  legacy.add("CGRIDMB",2);legacy.add("SGRIDMB",2);legacy.add("AMPGRIDMB",0.3);
  legacy.add("CEMBFUNC","0 1");legacy.add("SEMBFUNC","2 2");legacy.add("RCUTMB",5);legacy.add("RCTYPEMB","Cut_Poly");
  DC_Selector old(legacy),modern(fresh);
  auto values=[](DM_Base &d) {rho_type r;d.init_rhoi(r);d.calc_rho(73,73,1.37,1.37*1.37,Vec3d(1.37,0,0),r);aed_type v(d.size());v.set_zero();d.calc_aed(r,v);return v;};
  auto a=values(*modern.dmb),b=values(*old.dmb);
  for(bool reverse:{false,true}) {
    auto joined=legacy;joined.append_block(embed_block(spec));joined.remove("TYPEMB");
    joined.add("TYPEMB",reverse?"DM_REAM 0 1 1 1 2 2 0 0 Ta Ta @ta":"@ta DM_REAM 0 1 1 1 2 2 0 0 Ta Ta");
    DC_Selector combined(joined);auto all=values(*combined.dmb);REQUIRE(all.size()==5);
    for(std::size_t i=0;i<a.size();++i)REQUIRE(all(i+(reverse?2:0))==a(i));
    for(std::size_t i=0;i<b.size();++i)REQUIRE(all(i+(reverse?0:3))==b(i));
    REQUIRE_FALSE(combined.dmb->embf0_mode().has_value());
    auto bad=joined;auto broken=spec;broken.density.amplitudes[0]=-1;bad.replace_blocks({embed_block(broken)});
    REQUIRE_THROWS(DC_Selector(bad));  // the constructor refuses it
  }
}

TEST_CASE("DM_Embed component metadata counts only its owned embedding columns", "[unified-dm][metadata]") {
  auto parent=embed_config();auto second=embed_specs(parent).at(0);second.id="tb";
  parent.append_block(embed_block(second));DC_Selector all(parent);SeedView seed(parent);
  for(const auto &child:embed_contexts(parent)) {
    std::unique_ptr<DM_Base> descriptor(factory<DM_Base,const Context&>(child.get<std::string>("TYPEMB"),child));
    auto meta=descriptor->meta();REQUIRE(meta.has_value());REQUIRE(bool(meta->expected_columns));
    REQUIRE(meta->expected_columns(seed)==descriptor->size());
  }
}

TEST_CASE("DM_Embed analytical routing refuses unknown components and zero vector indices", "[unified-dm][derivatives]") {
  auto c=embed_config();DC_Selector selector(c);rho_type derivative;selector.dmb->init_rhoi(derivative);
  for(const auto &path:{"ta.other.centres","ta.other.eta"})
    REQUIRE_FALSE(selector.dmb->calc_drhoi_dtheta(path,1,73,73,1.3,1.69,Vec3d(1.3,0,0),derivative));
  REQUIRE_FALSE(selector.dmb->calc_drhoi_dtheta("ta.density.centres",0,73,73,1.3,1.69,Vec3d(1.3,0,0),derivative));
}

#include <tadah/core/stats/data_stats.h>
#include <optional>

/* Pins: the density cutoff of a DM_Embed component (DENSITY CUTOFF RADIUS,
 * the metadata key TA.DENSITY.CUTOFF.RADIUS) has the check of every cutoff
 * (cutoff_reach_check): for the component of embed_config() (RADIUS 6), on
 * Ta distances from 2.25 A it passes, on Ta distances from 6.5 A it fails,
 * the message naming TA.DENSITY.CUTOFF.RADIUS, 6 and 6.5 A, and on data
 * with atoms but no pair it fails, naming the key; a component without a
 * cutoff (TYPE NONE) has no such key.
 * Before the fix: the metadata of DM_Embed had no check, and tadah train
 * under AUDIT error trained a component whose RADIUS holds no neighbour
 * distance, its density 0 for every atom. */
TEST_CASE("DM_Embed's density cutoff fails when it holds no neighbour "
          "distance",
          "[unified-dm][metadata][cutoff]") {
  auto ta_stats = [](double r_min) {
    tadah::core::stats::DataStats d;
    d.n_atoms = 100;
    d.n_structures = 10;
    d.elements = {"Ta"};
    tadah::core::stats::PerPairStats pp;
    pp.elements = {"Ta", "Ta"};
    pp.n_pairs = 1000;
    pp.r_min = r_min;
    pp.r_max = 7.5;
    for (std::size_t i = 0; i < pp.r_percentiles.size(); ++i)
      pp.r_percentiles[i] = r_min + 0.1 * static_cast<double>(i);
    d.per_pair.push_back(pp);
    return d;
  };
  auto radius_check = [](const Context &parent) -> const ParamMeta * {
    static std::optional<DescriptorMeta> meta;
    meta.reset();
    for (const auto &child : embed_contexts(parent)) {
      std::unique_ptr<DM_Base> descriptor(factory<DM_Base, const Context &>(
          child.get<std::string>("TYPEMB"), child));
      meta = descriptor->meta();
    }
    REQUIRE(meta.has_value());
    for (const auto &p : meta->params)
      if (p.key == "TA.DENSITY.CUTOFF.RADIUS") return &p;
    return nullptr;
  };
  const Context parent = embed_config();
  const ParamMeta *radius = radius_check(parent);
  REQUIRE(radius != nullptr);
  REQUIRE(static_cast<bool>(radius->check));
  const SeedView seed(parent);
  CHECK(is_ok(radius->check(ta_stats(2.25), seed)));
  const HealthVerdict below = radius->check(ta_stats(6.5), seed);
  const std::string message = verdict_message(below);
  INFO(message);
  CHECK(is_fail(below));
  CHECK(message.find("TA.DENSITY.CUTOFF.RADIUS = 6 ") != std::string::npos);
  CHECK(message.find("(6.5 Å)") != std::string::npos);
  tadah::core::stats::DataStats none = ta_stats(2.25);
  none.per_pair.clear();
  const HealthVerdict no_pair = radius->check(none, seed);
  INFO(verdict_message(no_pair));
  CHECK(is_fail(no_pair));
  CHECK(verdict_message(no_pair).find("TA.DENSITY.CUTOFF.RADIUS") !=
        std::string::npos);
  CHECK(radius_check(embed_config("Blip5", "Gaussian", "NONNEG", "NONE")) ==
        nullptr);
}

namespace {
/* The lines of the configuration of embed_config(), its DESCRIPTOR block
 * from line 6, with the DESCRIPTOR, PAIRS, CENTRES and ETA lines of its
 * DENSITY and the CENTRES line of its EMBEDDING continued: each ends with a
 * backslash, a comment after one of them, and continues on the next line;
 * @p again adds a second DENSITY ETA line, continued, on lines 17 to 18. */
std::string continued_embed_text(bool again = false) {
  return std::string("VERBOSE 0\nINIT2B false\nINITMB true\nATOM Ta\n"
                     "MODEL M_BLR BF_Linear\n"
                     "DESCRIPTOR ta \\\n    DM_Embed\n"
                     "PAIRS Ta \\\nTa\n"
                     "DENSITY\nBASIS Blip5\nFORM NONNEG\n"
                     "CENTRES 1 \\  # the first\n  2\n"
                     "ETA 2 \\\n2\n") +
         (again ? "ETA 2 \\\n  2\n" : "") +
         "AMPLITUDES 0.4 0.2\nCUTOFF\nTYPE Cut_Poly\nRADIUS 6\nENDCUTOFF\n"
         "ENDDENSITY\nEMBEDDING\nBASIS Gaussian\n"
         "CENTRES 0 \\\n  0.5 \\\n  1\n"
         "ETA 2 2 2\nREFERENCE ZERO\nENVELOPE\nTYPE OFF\nENDENVELOPE\n"
         "ENDEMBEDDING\nENDDESCRIPTOR\n";
}
}  // namespace

/* Pins: a line of a DESCRIPTOR block that ends with a backslash continues
 * on the next line, as every line of a configuration file: the block of
 * embed_config() with its header, PAIRS, CENTRES and ETA lines continued
 * (continued_embed_text()) gives the block as written (the same spec, as
 * embed_block() writes it, and the same descriptor values at r = 1.27),
 * and a message that names a line of the block names the last line of a
 * continued line: a second DENSITY ETA line on lines 17 to 18, "DM_Embed:
 * duplicate field DENSITY.ETA at line 18".
 * Before the fix: the parse refused the block, a word of a continued line
 * alone on its line read as a section ("Mismatched ENDDENSITY on line 22;
 * expected END2"); with the configuration parser joining the lines, the
 * block reader still read the lines as written ("DM_Embed: header must be
 * DESCRIPTOR <id> DM_Embed"). */
TEST_CASE("DM_Embed reads a block whose lines continue",
          "[unified-dm][continuation]") {
  const Context written = embed_config();
  std::istringstream in(continued_embed_text());
  const Context continued = CoreUserConfigParser().parse(in);
  REQUIRE(embed_specs(continued).size() == 1u);
  CHECK(embed_block(embed_specs(continued).at(0)).lines ==
        embed_block(embed_specs(written).at(0)).lines);
  DC_Selector a(written), b(continued);
  CHECK(energy(*a.dmb, 1.27) == energy(*b.dmb, 1.27));
  std::istringstream twice(continued_embed_text(true));
  const Context duplicate = CoreUserConfigParser().parse(twice);
  REQUIRE_THROWS_WITH(embed_specs(duplicate),
                      Catch::Matchers::StartsWith(
                          "DM_Embed: duplicate field DENSITY.ETA at line 18"));
}

namespace {
// Eleven embedding functions centred on 0 to 10: ETA 1 (unit spacing), or
// ETA in powers of two, whose support edges also fall between the knots.
const std::vector<std::string> embed_families{
  "Blip","Blip5","Knot5","WendlandC2","WendlandC4","Gaussian"};
const std::vector<double> unit_eta{1,1,1,1,1,1,1,1,1,1,1},
                          mixed_eta{1,2,0.5,1,4,1,0.5,2,1,4,1};
Context support_config(const std::string &embedding,const std::string &reference,
                       const std::string &envelope,const std::vector<double> &eta) {
  PeriodicTable::initialize();
  std::ostringstream text;
  text<<"VERBOSE 0\nINIT2B false\nINITMB true\nATOM Ta\n"
        "MODEL M_BLR BF_Linear\nDESCRIPTOR ta DM_Embed\nPAIRS Ta Ta\n"
        "DENSITY\nBASIS Blip5\nFORM NONNEG\nCENTRES 1 2\nETA 2 2\n"
        "AMPLITUDES 0.4 0.2\nCUTOFF\nTYPE Cut_Poly\nRADIUS 6\nENDCUTOFF\n"
        "ENDDENSITY\nEMBEDDING\nBASIS "<<embedding<<"\nCENTRES";
  for(int i=0;i<11;++i) text<<' '<<i;
  if(embedding=="Knot5") text<<"\nDEGREES 5 3 5 3 5 3 5 3 5 3 5";
  else {text<<"\nETA"; for(double x:eta) text<<' '<<x;}
  text<<"\nREFERENCE "<<reference<<"\nENVELOPE\nTYPE "<<envelope<<"\n"
      <<(envelope=="OFF"?"":"CUTOFF 6\n")<<"ENDENVELOPE\nENDEMBEDDING\nENDDESCRIPTOR\n";
  std::istringstream in(text.str());
  return CoreUserConfigParser().parse(in);
}
// The functions whose closed support contains q, from the definitions of
// the bases: |eta (q - centre)| <= 2 (Blip), 3 (Blip5), 1 (Wendland), q >=
// centre (Knot5 truncated powers), every Gaussian.
std::vector<std::size_t> support_of(const std::string &family,
                                    const std::vector<double> &eta,double q) {
  std::vector<std::size_t> out;
  for(std::size_t i=0;i<11;++i) {
    const double c=static_cast<double>(i);
    const double reach=family=="Blip"?2:family=="Blip5"?3:1;
    const bool in=family=="Gaussian" || (family=="Knot5"?q>=c:
                  std::abs(q-c)<=reach/eta[i]);
    if(in) out.push_back(i);
  }
  return out;
}
const std::vector<double> support_points{0,0.75,2,4.25,4.5,4.75,5,6.3,13};
bool close14(double x,double ref) {
  return std::abs(x-ref)<=1e-14*std::abs(ref);
}
}

TEST_CASE("DM_Embed evaluates the embedding kernel only for the functions whose support contains the density",
          "[unified-dm][support]") {
  for(const auto &family:embed_families)
    for(const auto *eta:{&unit_eta,&mixed_eta})
      for(const auto &reference:{"ZERO","FREE"})
        for(const auto &env:{"OFF","Smoothstep2"})
          for(double q:support_points) {
            CAPTURE(family,eta==&mixed_eta,reference,env,q);
            auto c=support_config(family,reference,env,*eta);
            EmbedEvaluator e(embed_specs(c).at(0));
            EmbedProbe probe; e.probe(&probe);
            aed_type a(11),d(11); a.set_zero(); d.set_zero();
            e.embedding_values(q,a,0,d,0);
            const auto expected=support_of(family,*eta,q);
            REQUIRE(probe.kernels==expected);
            REQUIRE(probe.envelopes==1);
            probe=EmbedProbe{};
            t_type w(11); for(std::size_t i=0;i<11;++i) w(i)=1+0.1*i;
            double v,dv; e.embedding_sum(w,0,q,v,dv);
            REQUIRE(probe.kernels==expected);
            REQUIRE(probe.envelopes==1);
            // With equal widths (supports in the order of the functions) the
            // force loop reads the derivatives of those functions alone.
            if(eta!=&unit_eta) continue;
            DC_Selector s(c);
            rho_type rho; s.dmb->init_rhoi(rho); rho(0)=q;
            aed_type x(11); x.set_zero(); s.dmb->calc_aed(rho,x);
            const double r=1.9; const Vec3d v3(0.6*r,0.8*r,0);
            fd_type f(11),g(11); f.set_zero(); g.set_zero();
            s.dmb->calc_dXijdri(73,73,r,r*r,v3,rho,f);
            for(std::size_t i=0;i<11;++i)
              if(std::find(expected.begin(),expected.end(),i)==expected.end())
                rho(1+i)=std::numeric_limits<double>::quiet_NaN();
            s.dmb->calc_dXijdri(73,73,r,r*r,v3,rho,g);
            for(std::size_t i=0;i<11;++i) for(std::size_t k=0;k<3;++k)
              REQUIRE(g(i,k)==f(i,k));
          }
}

TEST_CASE("DM_Embed descriptors, energies, forces, F and parameter derivatives agree with the evaluation of every function",
          "[unified-dm][support]") {
  for(const auto &family:embed_families)
    for(const auto *eta:{&unit_eta,&mixed_eta})
      for(const std::string reference:{"ZERO","FREE"})
        for(const std::string env:{"OFF","Smoothstep2"}) {
          auto c=support_config(family,reference,env,*eta);
          DC_Selector s(c);
          const auto &e=dynamic_cast<const DM_Embed&>(*s.dmb).evaluator();
          t_type w(11); for(std::size_t i=0;i<11;++i) w(i)=1+0.1*i;
          for(double q:support_points) {
            CAPTURE(family,eta==&mixed_eta,reference,env,q);
            rho_type rho; s.dmb->init_rhoi(rho); rho(0)=q;
            aed_type a(11); a.set_zero(); s.dmb->calc_aed(rho,a);
            double energy=0,ref_energy=0,ref_f=0,ref_fp=0;
            std::vector<EmbedJet> ref(11);
            for(std::size_t i=0;i<11;++i) {
              ref[i]=e.embedding(i,q);
              REQUIRE(close14(a(i),ref[i].value));
              REQUIRE(close14(rho(1+i),ref[i].deriv));
              energy+=w(i)*a(i); ref_energy+=w(i)*ref[i].value;
              ref_f+=w(i)*ref[i].value; ref_fp+=w(i)*ref[i].deriv;
            }
            REQUIRE(close14(energy,ref_energy));
            double f,fp; s.dmb->eam_embed(w,q,f,fp);
            REQUIRE(close14(f,ref_f)); REQUIRE(close14(fp,ref_fp));
            const double r=1.9; const Vec3d v3(0.6*r,0.8*r,0);
            // The pair density (weight 1) and the forces from both atoms.
            const auto pair=e.density(r);
            double dv,dd; s.dmb->eam_density(73,73,r,dv,dd);
            REQUIRE(close14(dv,pair.value)); REQUIRE(close14(dd,pair.deriv));
            fd_type fd(11); fd.set_zero();
            s.dmb->calc_dXijdri_dXjidri(73,73,r,r*r,v3,rho,rho,fd);
            for(std::size_t i=0;i<11;++i) for(std::size_t k=0;k<3;++k) {
              const double one=pair.deriv/r*ref[i].deriv*v3[k];
              REQUIRE(close14(fd(i,k),one+one));
            }
            // Derivatives with respect to an embedding centre, the envelope
            // cutoff and a density amplitude.
            std::vector<std::pair<std::string,int>> params{
              {"TA.EMBEDDING.CENTRES",5},{"TA.DENSITY.AMPLITUDES",2}};
            if(env!="OFF") params.push_back({"TA.EMBEDDING.ENVELOPE.CUTOFF",0});
            rho_type drho; s.dmb->init_rhoi(drho); drho(0)=0.7;
            for(const auto &[name,pos]:params) {
              CAPTURE(name);
              const bool density=name.find("DENSITY")!=std::string::npos;
              const char field=name.find("CENTRES")!=std::string::npos?'c':
                               density?'a':'e';
              const std::size_t index=pos>0?pos-1:0;
              aed_type da(11); da.set_zero();
              REQUIRE(s.dmb->calc_daed_dtheta(name,pos,rho,drho,da));
              fd_type df(11); df.set_zero();
              REQUIRE(s.dmb->calc_dXijdri_dtheta(name,pos,73,73,r,r*r,v3,rho,drho,df));
              const auto den=e.density(r);
              const auto dden=density?e.density(r,field,index):EmbedJet{};
              for(std::size_t i=0;i<11;++i) {
                const auto j=e.embedding(i,q,density?' ':field,index);
                REQUIRE(close14(da(i),density?j.deriv*drho(0):j.value));
                const double term=density?dden.deriv*j.deriv+den.deriv*j.second*drho(0)
                                         :den.deriv*j.deriv;
                for(std::size_t k=0;k<3;++k)
                  REQUIRE(close14(df(i,k),1.0/r*term*v3[k]));
              }
            }
          }
        }
}

/* Pins: a DM_Embed density under TYPE Cut_Dummy is refused, the message
 * naming TYPE NONE: "DM_Embed: unsuitable spatial cutoff 'Cut_Dummy': a
 * density of compact support takes TYPE NONE, which cuts it off at the end
 * of its last support (<source>:6)".
 * Before the fix: "DM_Embed: unsuitable spatial cutoff 'Cut_Dummy'
 * (<source>:6)", without the cutoff to take. */
TEST_CASE("DM_Embed refuses TYPE Cut_Dummy naming TYPE NONE",
          "[unified-dm][cutoff]") {
  auto c = embed_config("Blip5", "Gaussian", "NONNEG", "Cut_Dummy");
  try {
    (void)embed_specs(c);
    FAIL("TYPE Cut_Dummy was accepted");
  } catch (const std::exception &e) {
    const std::string m = e.what();
    INFO(m);
    CHECK(m.rfind("DM_Embed: unsuitable spatial cutoff 'Cut_Dummy': a "
                  "density of compact support takes TYPE NONE, which cuts it "
                  "off at the end of its last support (", 0) == 0);
  }
}

/* Pins: under TYPE NONE the radius of a density in a fit is the end of its
 * last support. For embed_config()'s Blip5 density (centres 1 and 2, eta 2:
 * support half-width 1.5, ends 2.5 and 3.5) with RADIUS 6:
 *  - derive_embed_radii sets RADIUS 3.5, returns {ta, 6, 3.5}, keeps the
 *    block's source and first line, and the descriptor's cutoff and RCUTMAX
 *    follow; a second call changes nothing;
 *  - normalize_knot_rcut does it with the WARNING "test: DESCRIPTOR ta:
 *    RADIUS 6 is above the end of the last density support (3.5): under
 *    CUTOFF TYPE NONE the radius is that end, 3.5, which the density
 *    CENTRES and their ETA or WIDTHS set.";
 *  - write_embed_coordinates derives it for a candidate: eta (2) 1 gives
 *    2 + 3 = 5, centres (1) 4.5 with eta (1) 2 gives 4.5 + 1.5 = 6;
 *  - normalize_potential_knot_rcut keeps the stated RADIUS of a potential
 *    (6), so the potential gives the energies it gave before;
 *  - under a smooth cutoff RADIUS is the stated one.
 * Before the fix: RADIUS stayed 6 in every case. */
TEST_CASE("DM_Embed under TYPE NONE takes its radius from its density "
          "supports in a fit", "[unified-dm][cutoff]") {
  {
    auto c = embed_config("Blip5", "Gaussian", "NONNEG", "NONE");
    const auto before = c.blocks("DESCRIPTOR");
    const auto changes = derive_embed_radii(c);
    REQUIRE(changes.size() == 1u);
    CHECK(changes[0].id == "ta");
    CHECK(changes[0].stated == 6.0);
    CHECK(changes[0].derived == 3.5);
    CHECK(embed_specs(c)[0].radius == 3.5);
    const auto after = c.blocks("DESCRIPTOR");
    REQUIRE(after.size() == 1u);
    CHECK(after[0].source == before[0].source);
    CHECK(after[0].first_line == before[0].first_line);
    CHECK(c.get<double>("RCUTMAX") == 3.5);
    DC_Selector s(c);
    CHECK(s.dmb->get_rcut() == 3.5);
    CHECK(derive_embed_radii(c).empty());
  }
  {
    auto c = embed_config("Blip5", "Gaussian", "NONNEG", "NONE");
    std::vector<tadah::models::potedit::KnotRcutNote> notes;
    REQUIRE(tadah::models::potedit::normalize_knot_rcut(c, "test", notes));
    REQUIRE(notes.size() == 1u);
    CHECK(notes[0].level == tadah::core::LogLevel::WARNING);
    CHECK(notes[0].text ==
          "test: DESCRIPTOR ta: RADIUS 6 is above the end of the last "
          "density support (3.5): under CUTOFF TYPE NONE the radius is that "
          "end, 3.5, which the density CENTRES and their ETA or WIDTHS "
          "set.");
    CHECK(embed_specs(c)[0].radius == 3.5);
  }
  {
    auto c = embed_config("Blip5", "Gaussian", "NONNEG", "NONE");
    write_embed_coordinates(c, {{"ta.density.eta", {2.0, 1.0}}});
    CHECK(embed_specs(c)[0].radius == 5.0);
    write_embed_coordinates(c, {{"ta.density.centres", {4.5, 2.0}},
                                {"ta.density.eta", {2.0, 2.0}}});
    CHECK(embed_specs(c)[0].radius == 6.0);
  }
  {
    auto c = embed_config("Blip5", "Gaussian", "NONNEG", "NONE");
    CHECK_FALSE(
        tadah::models::potedit::normalize_potential_knot_rcut(c, "test"));
    CHECK(embed_specs(c)[0].radius == 6.0);
    DC_Selector s(c);
    CHECK(s.dmb->get_rcut() == 6.0);
  }
  {
    auto c = embed_config("Blip5", "Gaussian", "NONNEG", "Cut_Poly");
    CHECK(derive_embed_radii(c).empty());
    std::vector<tadah::models::potedit::KnotRcutNote> notes;
    CHECK_FALSE(tadah::models::potedit::normalize_knot_rcut(c, "test", notes));
    CHECK(embed_specs(c)[0].radius == 6.0);
  }
}

namespace {
/* A Ta block of FORM SIGNED whose pair density has both signs within its
 * RADIUS of 5 A, and an embedding whose first function does not vanish at
 * a density of 0, under @p envelope with CUTOFF 0.3. */
Context signed_config(const std::string &density, const std::string &embedding,
                      const std::string &reference,
                      const std::string &envelope) {
  PeriodicTable::initialize();
  std::string d = "BASIS " + density + "\nFORM SIGNED\n";
  if (density == "Poly4")
    d += "INNER 1.5\nAMPLITUDES 0.3 0.3\nCUTOFF\nTYPE NONE\n";
  else if (density == "Bessel")
    d += "AMPLITUDES 0.05 0.3\nCUTOFF\nTYPE NONE\n";
  else
    d += "CENTRES 1.5 3\nETA 2 2\nAMPLITUDES 0.4 -0.3\nCUTOFF\n"
         "TYPE Cut_Poly7\n";
  std::istringstream in(
      "VERBOSE 0\nINIT2B false\nINITMB true\nATOM Ta\n"
      "MODEL M_BLR BF_Linear\nDESCRIPTOR ta DM_Embed\nPAIRS Ta Ta\n"
      "DENSITY\n" + d + "RADIUS 5\nENDCUTOFF\nENDDENSITY\n"
      "EMBEDDING\nBASIS " + embedding + "\nCENTRES -0.1 0.1 0.3\n" +
      (embedding == "Knot5" ? "" : "ETA 2 2 2\n") + "REFERENCE " + reference +
      "\nENVELOPE\nTYPE " + envelope +
      "\nCUTOFF 0.3\nENDENVELOPE\nENDEMBEDDING\nENDDESCRIPTOR\n");
  return CoreUserConfigParser().parse(in);
}
/* The force sum_m (m+1) dX_m/dr of a pair at @p r, to energy(d, r). */
double radial_force(DM_Base &d, double r) {
  rho_type rho; d.init_rhoi(rho);
  d.calc_rho(73, 73, r, r * r, Vec3d(r, 0, 0), rho);
  aed_type a(d.size()); a.set_zero(); d.calc_aed(rho, a);
  fd_type f(d.size()); f.set_zero();
  d.calc_dXijdri(73, 73, r, r * r, Vec3d(r, 0, 0), rho, f);
  double out = 0;
  for (std::size_t i = 0; i < d.size(); ++i) out += (i + 1) * f(i, 0);
  return out;
}
}  // namespace

/* Pins: an enabled envelope is 0, with its derivatives, at every density
 * below 0. A pair of a FORM SIGNED block is evaluated at distances of
 * both signs of the density: the energy and the force are finite, the
 * force is the finite difference of the energy (but where the difference
 * spans a density of 0, at which SinInv has a kink), both are 0 at a
 * density below 0, and so is every parameter derivative there.
 * Before the fix: "DM_Embed: enabled envelope requires nonnegative total
 * density" at the first distance with a density below 0. */
TEST_CASE("DM_Embed with an envelope is 0 at a negative density",
          "[unified-dm][envelope]") {
  for (const std::string density : {"Blip5", "Gaussian", "Poly4", "Bessel"})
    for (const std::string embedding : {"Blip5", "Gaussian", "Knot5"})
      for (const std::string reference : {"ZERO", "FREE"})
        for (const std::string env : {"SinInv", "Smoothstep2", "Smoothstep4"}) {
          CAPTURE(density, embedding, reference, env);
          const auto c = signed_config(density, embedding, reference, env);
          DC_Selector s(c);
          DM_Base &d = *s.dmb;
          t_type w(3);
          for (std::size_t m = 0; m < 3; ++m) w(m) = m + 1;
          auto rho_at = [&](double r) {
            double v, dv;
            d.eam_density(73, 73, r, v, dv);
            return v;
          };
          const double h = 1e-5;
          int below = 0, above = 0;
          double largest = 0, lowest = 0, r_below = 0;
          for (int i = 0; i < 80; ++i) {
            const double r = 1.013 + 0.05 * i, q = rho_at(r);
            CAPTURE(r, q);
            const double e = energy(*s.dmb, r), f = radial_force(d, r);
            REQUIRE(std::isfinite(e));
            REQUIRE(std::isfinite(f));
            if ((rho_at(r - h) < 0) == (rho_at(r + h) < 0)) {
              const double fd =
                  (energy(*s.dmb, r + h) - energy(*s.dmb, r - h)) / (2 * h);
              REQUIRE(f == Approx(fd).margin(1e-6));
            }
            double v, dv;
            d.eam_embed(w, q, v, dv);
            REQUIRE(v == Approx(e).margin(1e-13));
            if (q < 0) {
              ++below;
              if (q < lowest) {
                lowest = q;
                r_below = r;
              }
              REQUIRE(e == 0.0);
              REQUIRE(f == 0.0);
              REQUIRE(dv == 0.0);
            } else if (q > 0) {
              ++above;
              largest = std::max(largest, std::abs(e));
            }
          }
          REQUIRE(below > 5);
          REQUIRE(above > 5);
          REQUIRE(largest > 1e-3);

          // The parameter derivatives of a nested fit, at the lowest density.
          const double r = r_below;
          const Vec3d x(r, 0, 0);
          rho_type rho; d.init_rhoi(rho);
          d.calc_rho(73, 73, r, r * r, x, rho);
          aed_type a(3); a.set_zero(); d.calc_aed(rho, a);
          for (const auto &binding : embed_bindings(c)) {
            CAPTURE(binding.path);
            rho_type drho; d.init_rhoi(drho);
            REQUIRE(d.calc_drhoi_dtheta(binding.path, 1, 73, 73, r, r * r, x,
                                        drho));
            aed_type da(3); da.set_zero();
            REQUIRE(d.calc_daed_dtheta(binding.path, 1, rho, drho, da));
            fd_type df(3); df.set_zero();
            REQUIRE(d.calc_dXijdri_dtheta(binding.path, 1, 73, 73, r, r * r, x,
                                          rho, drho, df));
            for (std::size_t m = 0; m < 3; ++m) {
              REQUIRE(da(m) == 0.0);
              REQUIRE(df(m, 0) == 0.0);
            }
          }
        }
}
