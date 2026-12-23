// SPDX-License-Identifier: LGPL-2.1-or-later
// Small potentials of the EAM form for the tests of tadah export
// (models::EamForm, models::eam_export): a D2_Blip5 pair term of four
// functions and one DM_Embed block (a Gaussian density, a Blip5 embedding
// function of four functions) for Ta and W, with BIAS true, or a DM_REAM
// block of the same embedding functions. Each knob of
// Knobs changes one line of the base potential.
#ifndef TADAH_TESTS_EAM_FORM_POTENTIALS_H
#define TADAH_TESTS_EAM_FORM_POTENTIALS_H

#include <fstream>
#include <string>

namespace eam_form_potentials {

struct Knobs {
  std::string atom = "Ta W";
  std::string bias = "true";
  std::string watom = "3 2";
  std::string model = "M_BLR   BF_Linear";
  std::string dimer = "false   0   false";
  std::string form = "NONNEG";
  std::string amplitudes = "1";
  std::string embedding_basis = "Blip5";
  std::string norm = "false";
  bool second_block = false;   // TYPEMB @ta, TYPEMB @tb
  // A DM_REAM block of this basis code (0 Blip, 1 Gaussian, 3 Blip5) in
  // place of DM_Embed: the same embedding centres and widths, a density
  // of one function of that basis.
  std::string ream_basis;
  bool many_body = true;       // false: INITMB false, no block
  bool atom_line = true;
};

inline std::string block(const std::string &id, const Knobs &k) {
  return "DESCRIPTOR " + id + " DM_Embed\n"
         "  PAIRS * *\n"
         "  DENSITY\n"
         "    BASIS Gaussian\n"
         "    CENTRES 0\n"
         "    ETA 0.15\n"
         "    FORM " + k.form + "\n"
         "    AMPLITUDES " + k.amplitudes + "\n"
         "    CUTOFF\n"
         "      TYPE Cut_Poly\n"
         "      RADIUS 5.5\n"
         "    ENDCUTOFF\n"
         "  ENDDENSITY\n"
         "  EMBEDDING\n"
         "    BASIS " + k.embedding_basis + "\n"
         "    CENTRES 0 2 4 6\n"
         "    ETA 0.8 0.8 0.8 0.8\n"
         "    REFERENCE ZERO\n"
         "    ENVELOPE\n"
         "      TYPE OFF\n"
         "    ENDENVELOPE\n"
         "  ENDEMBEDDING\n"
         "ENDDESCRIPTOR\n";
}

/* The keys of the DM_REAM block of k.ream_basis (its TYPEMB line apart). */
inline std::string ream(const Knobs &k) {
  const bool gauss = k.ream_basis == "1";
  return std::string(gauss ? "CGRIDMB           0\nSGRIDMB           0.15\n"
                           : "CGRIDMB           2.5\nSGRIDMB           1\n") +
         "AMPGRIDMB         " + k.amplitudes + "\n"
         "RHOFORM           " + k.form + "\n"
         "CEMBFUNC          0 2 4 6\n"
         "SEMBFUNC          0.8 0.8 0.8 0.8\n"
         "EMBF0             ZERO\n"
         "RCTYPEMB          Cut_Poly\n"
         "RCUTMB            5.5\n";
}

/* The potential: dsize = 2 (BIAS) + 4 (pair term) + 4 per block. */
inline std::string text(const Knobs &k = Knobs()) {
  std::string s = "POTENTIAL_FORMAT 1\n";
  const bool reamb = k.many_body && !k.ream_basis.empty();
  if (k.many_body && !reamb) s += block("ta", k);
  if (reamb) s += ream(k);
  if (k.many_body && k.second_block) s += block("tb", k);
  if (k.atom_line) s += "ATOM              " + k.atom + "\n";
  s += "BIAS              " + k.bias + "\n"
       "CGRID2B           2.5 3 3.5 4\n"
       "DIMER             " + k.dimer + "\n"
       "INIT2B            true\n"
       "INITMB            " + std::string(k.many_body ? "true" : "false") +
       "\n"
       "LSCALE            1\n"
       "MODEL             " + k.model + "\n"
       "NORM              " + k.norm + "\n"
       "RCTYPE2B          Cut_Poly\n"
       "RCUT2B            5\n"
       "SGRID2B           1.5 1.5 1.5 1.5\n"
       "TYPE2B            D2_Blip5   4   4   *   *\n";
  if (reamb)
    s += "TYPEMB            DM_REAM " + k.ream_basis + " 1 1 1 4 4 0 0 * *\n";
  else if (k.many_body)
    s += std::string("TYPEMB            @ta\n") +
         (k.second_block ? "TYPEMB            @tb\n" : "");
  s += "WATOM             " + k.watom + "\n";
  s += "WEIGHTS          ";
  if (k.bias == "true") s += " -1.5 -2.5";
  s += " 0.8 0.3 -0.2 0.05";
  if (k.many_body) s += " -0.6 -0.3 0.1 0.2";
  if (k.many_body && k.second_block) s += " -0.2 0.1 0.05 0.02";
  s += "\n";
  return s;
}

inline void write(const std::string &path, const Knobs &k = Knobs()) {
  std::ofstream(path) << text(k);
}

}  // namespace eam_form_potentials

#endif  // TADAH_TESTS_EAM_FORM_POTENTIALS_H
