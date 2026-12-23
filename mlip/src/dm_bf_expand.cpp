// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/design_matrix/functions/basis_functions/dm_bf_expand.h>
#include <tadah/mlip/design_matrix/functions/phi_row_block.h>
namespace tadah {
namespace mlip {

DM_BF_Expand::DM_BF_Expand() {}
DM_BF_Expand::DM_BF_Expand(const tadah::core::Context &c):
  tadah::models::Function_Base(c),
  DM_BF_Base(c),
  tadah::models::BF_Expand(c)
{}
size_t DM_BF_Expand::get_phi_cols(const tadah::core::Context &context)
{
  return weights_count(context.get<size_t>("DSIZE"));
}
// Column p < D is x_p (BF_Linear's); column D + p - N, p >= N, is x_p^2,
// whose derivative is 2 x_p times that of x_p.
void DM_BF_Expand::calc_phi_energy_row(tadah::core::phi_type &Phi, size_t &row,
                                       const Structure &, const StDescriptors &st_d)
{
  const size_t N = intercepts();
  PhiRowBlock acc(1, Phi.cols());
  for (size_t a=0; a<st_d.naed(); ++a) {
    const tadah::core::aed_type &aed = st_d.get_aed(a);
    const size_t D = aed.size();
    for (size_t p=0; p<D; ++p) acc(0,p) += aed(p);
    for (size_t p=N; p<D; ++p) acc(0,D+p-N) += aed(p)*aed(p);
  }
  acc.add_to(Phi,row);
  row++;
}
void DM_BF_Expand::calc_phi_force_rows(tadah::core::phi_type &Phi, size_t &row,
                                       const Structure &st, const StDescriptors &st_d)
{
  const size_t N = intercepts();
  PhiRowBlock acc(3, Phi.cols());
  for (size_t a=0; a<st.natoms(); ++a) {
    const tadah::core::aed_type &aedi = st_d.get_aed(a);
    for (size_t jj=0; jj<st_d.fd[a].size(); ++jj) {
      const size_t j=st.nn->idx[a][jj];
      const size_t aa = st.get_nn_iindex(a,j,jj);
      const tadah::core::fd_type &fdij = st_d.fd[a][jj];
      const tadah::core::fd_type &fdji = st_d.fd[j][aa];
      const tadah::core::aed_type &aedj = st_d.get_aed(j);
      const size_t D = fdij.rows();
      for (size_t k=0; k<3; ++k) {
        for (size_t p=0; p<D; ++p)
          acc(k,p) -= fdij(p,k) - fdji(p,k);
        for (size_t p=N; p<D; ++p)
          acc(k,D+p-N) -= 2.0*(fdij(p,k)*aedi(p) - fdji(p,k)*aedj(p));
      }
    }
    acc.add_to(Phi,row);
    row+=3;
  }
}
void DM_BF_Expand::calc_phi_stress_rows(tadah::core::phi_type &Phi, size_t &row,
                                        const Structure &st, const StDescriptors &st_d)
{
  const size_t N = intercepts();
  const double V_inv = 1/st.get_volume();
  PhiRowBlock acc(6, Phi.cols());
  for (size_t a=0; a<st.natoms(); ++a) {
    const tadah::core::Vec3d &ri = st(a).position;
    const tadah::core::aed_type &aedi = st_d.get_aed(a);
    for (size_t jj=0; jj<st_d.fd[a].size(); ++jj) {
      const size_t j=st.nn->idx[a][jj];
      const size_t aa = st.get_nn_iindex(a,j,jj);
      const tadah::core::fd_type &fdij = st_d.fd[a][jj];
      const tadah::core::fd_type &fdji = st_d.fd[j][aa];
      const tadah::core::Vec3d &rj = st.nn_pos(a,jj);
      const tadah::core::aed_type &aedj = st_d.get_aed(j);
      const size_t D = fdij.rows();
      size_t mn=0;
      for (size_t x=0; x<3; ++x) {
        for (size_t y=x; y<3; ++y) {
          const double s = V_inv*0.5*(ri(x)-rj(x));
          for (size_t p=0; p<D; ++p)
            acc(mn,p) += s*(fdij(p,y) - fdji(p,y));
          for (size_t p=N; p<D; ++p)
            acc(mn,D+p-N) += s*2.0*(fdij(p,y)*aedi(p) - fdji(p,y)*aedj(p));
          mn++;
        }
      }
    }
  }
  acc.add_to(Phi,row);
  row += 6;
}
ColumnLayout DM_BF_Expand::phi_layout(const ColumnLayout &descriptor_layout,
                                      const tadah::core::Context &) const
{
  // The linear columns are the descriptor's; the squares, which follow,
  // are one block the function owns.
  ColumnLayout L = descriptor_layout;
  const size_t d = descriptor_layout.total_cols();
  const size_t n = intercepts();
  if (d > n) {
    ColumnBlock b;
    b.descriptor_label = get_label();
    b.family = "BF";
    b.col_offset = d;
    b.col_count = d - n;
    L.blocks.push_back(b);
  }
  return L;
}
} // namespace mlip
} // namespace tadah
