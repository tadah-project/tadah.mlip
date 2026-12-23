// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_ATOM_ELEMENT_PAIRS_H
#define TADAH_MODELS_ATOM_ELEMENT_PAIRS_H

#include <tadah/core/context.h>
#include <tadah/models/descriptors/d_base.h>

#include <string>

namespace tadah {
namespace models {

/** \brief Why a fit refuses the elements of ATOM that no descriptor
 *  describes; "" when every element is described.
 *
 *  An element of the ATOM line of @p c is described when the two-body
 *  descriptor @p d2 or the many-body descriptor @p dm gives a value to its
 *  atoms with a neighbour of an element of ATOM
 *  (D_Base::describes_element(): a pair of the element with one of ATOM,
 *  `* *` and `* Fe` among them, on a TYPE2B or TYPEMB line, or a PAIRS line
 *  of a DESCRIPTOR block). A potential gives the atoms of an element that
 *  no descriptor describes zero force and an energy that does not depend
 *  on their positions (zero, or the intercept of the element under BIAS
 *  true), e.g.
 *
 *      ATOM Fe Ta, the elements of the run, has Fe, which no descriptor
 *      pairs with an element of ATOM (TYPE2B D2_Blip 4 4 Ta Ta), so the
 *      potential would give its atoms zero force and an energy that does
 *      not depend on their positions; a pair of Fe on that line, such as
 *      Fe Ta, * Fe or * *, is accepted
 *
 *  (one line). The descriptors are those that a fit of @p c builds
 *  (DC_Selector); a configuration without ATOM names no element.
 */
std::string undescribed_atom_elements(const tadah::core::Context &c,
                                      const D_Base &d2, const D_Base &dm);

} // namespace models
} // namespace tadah
#endif
