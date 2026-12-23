// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_EAM_SETFL_IO_H
#define TADAH_MODELS_EAM_SETFL_IO_H

#include <memory>
#include <string>
#include <vector>

namespace tadah {
namespace models {

/** \brief Reader and spline evaluator of tabulated EAM (setfl) potentials.
 *
 * Single-element setfl only (LAMMPS `eam/alloy` and `eam/fs` share an identical
 * single-element layout: one `frho`, one `rhor`, one `z2r`). This class lifts the
 * formerly-duplicated `read_setfl()` / `gen_splines()` out of \ref D2_EAM and
 * \ref DM_EAM into one reusable place and exposes the original tabulated
 * functions (and their cubic-spline tables).
 *
 * Cubic splines and the index arithmetic follow the LAMMPS pair_eam
 * implementation byte-for-byte so the hot-path consumers (\ref D2_EAM /
 * \ref DM_EAM `calc_*`) keep identical numerics and performance after the
 * refactor — they bind a `const&` to the relevant spline table once per call.
 *
 * \note Multi-element setfl and the older DYNAMO funcfl format are deliberately
 *       out of scope for v1; `read_setfl()` throws on `ntypes != 1`.
 */
class EAMSetflIO {
public:
  /** Order k of C^k of a spline of gen_spline() at its points (cutoffs.h):
   *  its value and slope are continuous there, its second derivative
   *  jumps. The functions of D2_EAM and DM_EAM have this order. */
  static constexpr int spline_order = 1;

  EAMSetflIO() = default;

  /** Parse a single-element setfl file, as LAMMPS pair eam/alloy reads
   *  one: lines 1-3 are comments; from line 4 on, '#' starts a comment and
   *  a line without words is skipped; then the element line '1 <symbol>',
   *  the grid 'nrho drho nr dr rcut' (exactly these words; it may span
   *  lines), the element record 'Z mass a lattice' (exactly these words; it
   *  may span lines up to its mass, and a and lattice are on the line of the
   *  mass: LAMMPS reads the record to the end of that line) and the F(rho),
   *  rho(r) and z2r(r) tables, each starting on a new line and ending at the
   *  end of one. Lines after the z2r table are not read.
   *
   *  @p key is the key that names the file (SETFL, or EAM of tadah
   *  expand): every message names the file with it, "SETFL file
   *  'Ta.eam.alloy'".
   *
   *  @throws std::runtime_error naming the file (and the line and the field
   *          where there is one) if the file is missing, declares more than
   *          one element type or is malformed: nrho or nr not a whole number
   *          from 3 to 2147483647 (the spline reads a table's third point);
   *          drho, dr or rcut not a positive finite number; r tables that
   *          end more than one step before rcut (nr x dr below rcut by more
   *          than 1e-4 of it: LAMMPS and tadah take a table's last value at
   *          every r past its last point, (nr - 1) x dr; a cutoff at the last
   *          point, before it or one step past it, rcut = nr x dr, is read)
   *          or an rcut / dr above 2147483647 (the spline index of a distance
   *          below rcut is an int); Z not a whole
   *          number; the mass or the lattice constant not a finite number; a
   *          record with a word too many or too few; an element record split
   *          after its mass (a or lattice on a later line); a table value that is
   *          not a finite decimal number (core::parse_decimal_finite); a
   *          table shorter than its count, or whose last line holds words
   *          after its last value. A refused file leaves this object as it
   *          was. */
  void read_setfl(const std::string &path, const std::string &key);

  /** Parse the contents @p text of a single-element setfl file, as
   *  read_setfl() parses the file; @p path names it (path() and the
   *  messages), with the key @p key that names it in the messages. */
  void read_setfl_text(const std::string &text, const std::string &path,
                       const std::string &key);

  /** Build LAMMPS-style cubic splines for all three tabulated functions.
   *  Must be called after read_setfl(). */
  void build_splines();

  // -------- raw grid / metadata accessors --------
  int    nrho()  const { return nrho_; }
  double drho()  const { return drho_; }
  int    nr()    const { return nr_; }
  double dr()    const { return dr_; }
  double rdr()   const { return rdr_; }
  double rdrho() const { return rdrho_; }
  double rcut()  const { return rcut_; }
  double rhomax()const { return rhomax_; }
  int    atomic_number() const { return atomic_number_; }
  double atomic_mass()   const { return atomic_mass_; }
  double lattice_param() const { return lattice_param_; }
  /** Ground-state lattice label, normalised to lower case (e.g. "fcc"); the
   *  setfl field has no fixed case convention. The element record must
   *  hold it (read_setfl() refuses one without it). */
  const std::string &lattice() const { return lattice_; }
  /** The lattice label exactly as written in the file (original case), for
   *  messages. */
  const std::string &lattice_raw() const { return lattice_raw_; }
  const std::string &element() const { return element_; }
  const std::string &path()    const { return file_path_; }

  // -------- raw tabulated arrays --------
  const std::vector<double> &frho() const { return frho_; }
  const std::vector<double> &rhor() const { return rhor_; }
  const std::vector<double> &z2r()  const { return z2r_; }

  // -------- spline tables (hot-path consumers bind a const& once) --------
  const std::vector<std::vector<double>> &frho_spline() const { return frho_spline_; }
  const std::vector<std::vector<double>> &rhor_spline() const { return rhor_spline_; }
  const std::vector<std::vector<double>> &z2r_spline()  const { return z2r_spline_; }

  // -------- original-table evaluators --------
  /** Pair function \f$\phi(r) = z2r(r)/r\f$ (the physical two-body energy). */
  double phi_tab(double r) const;
  /** Raw z2r(r) = phi(r)*r spline value (finite at r=0, unlike phi_tab). */
  double z2_tab(double r) const;
  /** Electron density \f$\rho(r)\f$. */
  double rho_tab(double r) const;
  /** Embedding function \f$F(\rho)\f$; above rhomax() it continues linearly
   *  with the slope at rhomax(), as in LAMMPS. */
  double F_tab(double rho) const;

  /** LAMMPS-style natural cubic spline of `f` (size n) onto `spline` (size
   *  n+1 x 7). Mirrors the former D2_EAM::gen_splines byte-for-byte, and
   *  PairEAM::interpolate of LAMMPS (node slopes of five points, of three
   *  and two at the ends). */
  static void gen_spline(int n, double delta,
                         const std::vector<double> &f,
                         std::vector<std::vector<double>> &spline);

  /** The value @p v and the derivative @p d at @p x of a spline of
   *  gen_spline() over `n` points of reciprocal spacing `rdx`, as LAMMPS's
   *  pair_style eam evaluates it (segment clamped to [1, n-1], at most one
   *  spacing past its start). */
  static void eval_spline(const std::vector<std::vector<double>> &spline,
                          double x, double rdx, int n, double &v, double &d);

private:

  /** Evaluate a spline `value` at coordinate `x` with reciprocal spacing
   *  `rdx` over `n` points (1-based index, clamped to [1, n-1]). */
  static double eval_value(const std::vector<std::vector<double>> &spline,
                           double x, double rdx, int n);

  std::string file_path_;
  std::string element_;
  std::vector<double> frho_, rhor_, z2r_;
  int    nrho_ = 0;  double drho_ = 0;
  int    nr_   = 0;  double dr_   = 0;
  double rdr_  = 0;  double rdrho_ = 0;
  double rcut_ = 0;  double rhomax_ = 0;
  int    atomic_number_ = 0;
  double atomic_mass_   = 0;
  double lattice_param_ = 0;
  std::string lattice_;       // normalised to lower case
  std::string lattice_raw_;   // original case, as written in the file
  std::vector<std::vector<double>> frho_spline_, rhor_spline_, z2r_spline_;
};

/** \brief The setfl file @p path, read and splined (EAMSetflIO::read_setfl
 *  and build_splines), shared by every caller in the process that reads
 *  the same file with the same contents.
 *
 *  D2_EAM and DM_EAM take their tables from here: one SETFL serves both,
 *  and tadah hpo, which builds the descriptors of every evaluation anew,
 *  parses the file once. Each call reads the file; it returns the table it
 *  parsed earlier for this path (the path as given, in the working
 *  directory it names) when the file's bytes are the bytes it parsed then,
 *  and otherwise parses the file again (a table already handed out is not
 *  changed). So the contents a descriptor is built from are always the
 *  file's contents at that moment. Thread-safe.
 *
 *  @throws std::runtime_error if the file cannot be read or is not a
 *          single-element setfl file (read_setfl's messages, which name
 *          the file with the key @p key that names it). */
std::shared_ptr<const EAMSetflIO> shared_setfl(const std::string &path,
                                               const std::string &key);

} // namespace models
} // namespace tadah
#endif // TADAH_MODELS_EAM_SETFL_IO_H
