// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef D2_EAM_H
#define D2_EAM_H
#include <tadah/models/descriptors/d2/d2_base.h>
#include <tadah/models/eam/eam_setfl_io.h>

#include <memory>

namespace tadah {
namespace models {

/** \brief Pair-wise part for the Embedded Atom Method descriptor.
 *
 * \f[
 * V_i = \frac{1}{2} \sum_{j \neq i} \phi(r_{ij})
 * \f]
 *
 * This descriptor will load tabulated values for the two-body potential \f$ \phi \f$
 * from the setfl file (single element, LAMMPS `eam/alloy` or `eam/fs` layout)
 * named by `SETFL`.
 *
 * The TYPE2B line is `TYPE2B D2_EAM 0 <El El ...>`. The one parameter is a
 * placeholder, written 0: the line must carry it (a line without it is
 * refused), and the descriptor does not read it. Another value is ignored and
 * reported on standard error once per process.
 *
 * This descriptor is usually used together with the many-body descriptor
 * \ref DM_EAM, which reads the density and the embedding function from the
 * same SETFL file. The lines of a potential with both:
 *
 *     INIT2B   true
 *     TYPE2B   D2_EAM 0 Ta Ta
 *     RCTYPE2B Cut_Dummy
 *     RCUT2B   5.58190742024    # the setfl file's cutoff
 *     INITMB   true
 *     TYPEMB   DM_EAM 0 Ta Ta
 *     RCTYPEMB Cut_Dummy
 *     RCUTMB   5.58190742024
 *     SETFL    Ta.eam.alloy
 *
 * `RCUT2B` must be the cutoff of the setfl file (in a D2_mJoin, this
 * descriptor's own RCUT2B value): the file defines its functions up to that
 * cutoff. Another value is refused, naming both.
 *
 * `WATOM` does not weight this descriptor: the functions of the file
 * are used as they are. A fit refuses a WATOM with a value other than 1
 * when no descriptor of its configuration reads it (D2_EAM, DM_EAM and the
 * dummies D2_Dummy and DM_Dummy read none), naming the line; a potential
 * with one loads with a notice.
 */
class D2_EAM : public D2_Base {
private:
  /** The tables of the SETFL file, shared with every descriptor of the
   *  process that read the same file (shared_setfl()); null until built
   *  from a context. */
  std::shared_ptr<const EAMSetflIO> eam_;
  std::string lab="D2_EAM";

public:
  D2_EAM();
  D2_EAM(tadah::core::Context &context);
  D2_EAM(const tadah::core::Context& c);
  void calc_aed(
    const int Zi,
    const int Zj,
    const double rij,
    const double ,
    tadah::core::aed_type &aed,
    const double scale=1) const override;
  void calc_dXijdri(
    const int Zi,
    const int Zj,
    const double rij,
    const double rij_sq,
    tadah::core::fd_type &fd_ij,
    const double scale=1) const override;
  void calc_all(
    const int Zi,
    const int Zj,
    const double rij,
    const double rij_sq,
    tadah::core::aed_type &aed,
    tadah::core::fd_type &fd_ij,
    const double scale=1) const override;

  std::string label() const override;
  void init() override;
  std::optional<DescriptorMeta> meta() const override;
  /** The cutoff of the setfl file, for every value of the cutoff key ("" when
   *  the descriptor read no file: built with INIT2B/INITMB false). */
  std::string cutoff_fixed_by(std::size_t i) const override;
  /** The tables of the setfl file are evaluated unweighted. */
  bool reads_watom() const override { return false; }
  /** The tables of the setfl file, C^1 at their points (none when the
   *  descriptor read no file). */
  void smoothness_findings(std::vector<SmoothnessFinding> &out) const override;
};
} // namespace models
} // namespace tadah
#endif
