// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/st_descriptors.h>
namespace tadah {
namespace mlip {

StDescriptors::StDescriptors(const Structure &s, const tadah::core::Context &c):
    // fully initialize aed
    aeds(c.get<size_t>("DSIZE"), s.natoms()),
    // partially init fd
    fd(c.get<bool>("FORCE")  || c.get<bool>("STRESS") ? s.natoms() : 0)
    // fully initialize sd
    //sd(c.get<bool>("STRESS") ? c.get<size_t>("DSIZE"),6 : 0,6)
{
    // fd: one fd_type of DSIZE rows per neighbour of each atom, each a view
    // of its 3 DSIZE values in fd_storage, all set to 0.
    if (c.get<bool>("FORCE") || c.get<bool>("STRESS")) {
        const size_t dsize = c.get<size_t>("DSIZE");
        size_t pairs = 0;
        for (size_t i=0; i<fd.size(); ++i) pairs += s.nn_size(i);
        fd_storage = detail::FdStorage(3 * dsize * pairs);
        double *values = fd_storage.data();
        for (size_t i=0; i<fd.size(); ++i) {
            const size_t nn = s.nn_size(i);
            fd[i].reserve(nn);
            for (size_t k=0; k<nn; ++k) {
                fd[i].emplace_back(values, dsize);
                values += 3 * dsize;
            }
        }
    }

}
StDescriptors::StDescriptors() {}

tadah::core::aed_type & StDescriptors::get_aed(const size_t i) {
    return aeds.col(i);
}

const tadah::core::aed_type &StDescriptors::get_aed(const size_t i) const {
    return aeds.col(i);
}
tadah::core::rho_type& StDescriptors::get_rho(const size_t i) {
    return rhos.col(i);
}
size_t StDescriptors::naed() const {
    return aeds.cols();
}
size_t StDescriptors::dim() const {
    return aeds.rows();
}
} // namespace mlip
} // namespace tadah
