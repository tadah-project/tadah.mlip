// SPDX-License-Identifier: GPL-2.0-only
/* ----------------------------------------------------------------------
   LAMMPS - Large-scale Atomic/Molecular Massively Parallel Simulator
http://lammps.sandia.gov, Sandia National Laboratories
Steve Plimpton, sjplimp@sandia.gov

Copyright (2003) Sandia Corporation.  Under the terms of Contract
DE-AC04-94AL85000 with Sandia Corporation, the U.S. Government retains
certain rights in this software.  This software is distributed under
the GNU General Public License.

See the README file in the top-level LAMMPS directory.
------------------------------------------------------------------------- */

/*----------------------------------------------------------------------*/
/* Contributing author: Marcin Kirsz | marcin.kirsz@ed.ac.uk            */
/* The University of Edinburgh       | https://github.com/tadah-project  */
/*----------------------------------------------------------------------*/

#include "pair_tadah.h"

#include "atom.h"
#include "comm.h"
#include "domain.h"
#include "error.h"
#include "fix.h"
#include "force.h"
#include "memory.h"
#include "molecule.h"
#include "neighbor.h"
#include "neigh_list.h"
#include "neigh_request.h"
#include "pair_hybrid.h"

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/potential_format.h>
#include <tadah/models/descriptors/dm/embf0.h>
#include <tadah/models/descriptors/dm/rhoform.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <unordered_map>

using namespace LAMMPS_NS;

/* Per-thread staged EXTERN potential -- see stage_extern() in the header.
 * Function-local static so initialization order is a non-issue. */
static std::shared_ptr<tadah::LammpsTadah>& staged_extern_slot()
{
  static thread_local std::shared_ptr<tadah::LammpsTadah> slot;
  return slot;
}

void PairTadah::stage_extern(std::shared_ptr<tadah::LammpsTadah> pot)
{
  staged_extern_slot() = std::move(pot);
}

void PairTadah::clear_staged_extern()
{
  staged_extern_slot().reset();
}

/* Sizes the per-atom descriptor and density arrays of the potential @p lt
 * for the @p nmax atoms LAMMPS holds (local and ghost, atom->nmax). They
 * belong to the potential object, which a pair_coeff can replace (a file,
 * an EXTERN with another staged object) and a driver can share between
 * LAMMPS instances, so their own size decides: a count kept by the pair
 * style left the arrays of a new object empty, and the kernel wrote
 * through them. */
static void size_per_atom_arrays(tadah::LammpsTadah &lt, int nmax)
{
  const std::size_t n = static_cast<std::size_t>(nmax);
  if (lt.rhos.rows() != lt.S.density_size() || lt.rhos.cols() != n)
    lt.rhos.resize(lt.S.density_size(), n);
  if (lt.aeds.rows() != lt.S.descriptor_size() || lt.aeds.cols() != n)
    lt.aeds.resize(lt.S.descriptor_size(), n);
  if (lt.pair_aed.size() != lt.S.descriptor_size())
    lt.pair_aed = tadah::core::aed_type(lt.S.descriptor_size());
}

/* The capture of the weight derivatives (LammpsTadah::capture_adjoint_state,
 * AdjointSnapshot) by the kernels of the linear models, in three steps: the
 * rows cleared before the pairs, one call for each pair, the rows of the
 * ghost atoms added to those of their owners at the end. */

/* Stops where the capture has no derivatives to give: for a non-linear
 * model, whose energy is not a sum of weights times descriptors, and on
 * more than one MPI process. On one, every ghost atom has its owner among
 * the local atoms, and the strain rows and the descriptors are those of the
 * whole system, as the readers take them. */
static void require_capture_possible(LAMMPS *lmp, tadah::LammpsTadah &lt)
{
  if (!lt.linear)
    lmp->error->all(FLERR, "pair_style tadah: the derivatives of the forces, "
                    "the virial and the energy with respect to the linear "
                    "parameters (WEIGHTS) are computed for linear models "
                    "only (MODEL with BF_Linear or Kern_Linear); this "
                    "potential has MODEL {} {}", lt.c.get<std::string>("MODEL", 0),
                    lt.c.get<std::string>("MODEL", 1));
  if (lmp->comm->nprocs > 1)
    lmp->error->all(FLERR, "pair_style tadah: the derivatives of the forces, "
                    "the virial and the energy with respect to the linear "
                    "parameters (WEIGHTS) are computed on one MPI process "
                    "only; this LAMMPS runs on {}", lmp->comm->nprocs);
}

static void start_capture(LAMMPS *lmp, tadah::LammpsTadah &lt)
{
  require_capture_possible(lmp, lt);
  // With newton on, the force on a ghost atom is a part of its owner's.
  const int n =
      lmp->atom->nlocal + (lmp->force->newton_pair ? lmp->atom->nghost : 0);
  lt.adjoint_snapshot.reset(static_cast<std::size_t>(n),
                            lt.S.descriptor_size());
}

/* The share of a pair in the energy and the virial of the system, as
 * Pair::ev_tally takes it: with newton off a pair of a local and a ghost
 * atom is listed at both atoms. */
static double pair_share(int j, int nlocal, bool newton_pair)
{
  return newton_pair || j < nlocal ? 1.0 : 0.5;
}

/* Adds the pair (i, j) to the captured derivatives. @p fd is its force
 * descriptor, with F_i[k] = -sum_c fd(c,k) w_c the force of the pair on i
 * and its opposite that on j, which is added where the kernel adds that
 * force; @p delij = x_i - x_j. */
static void capture_pair(tadah::AdjointSnapshot &s, int i, int j, int nlocal,
                         bool newton_pair, const tadah::core::fd_type &fd,
                         const tadah::core::Vec3d &delij)
{
  const std::size_t n_desc = s.n_desc;
  const bool on_j = newton_pair || j < nlocal;
  for (std::size_t k = 0; k < 3; ++k) {
    double *row_i = s.row_ptr(static_cast<std::size_t>(i), k);
    for (std::size_t c = 0; c < n_desc; ++c) row_i[c] -= fd(c, k);
    if (!on_j) continue;
    double *row_j = s.row_ptr(static_cast<std::size_t>(j), k);
    for (std::size_t c = 0; c < n_desc; ++c) row_j[c] += fd(c, k);
  }

  /* The strain rows. Under x -> (I + eps) x the pair's vector changes by
   * eps . delij, and its energy by fd . (eps . delij) per unit weight; the
   * rows have the sign of the force. box_dofs 1: eps the identity;
   * box_dofs 6: xx, yy, zz, yz, xz, xy, a shear strain half in each of its
   * two entries (voigt_basis of LammpsHessianAssembler). */
  if (s.box_dofs != 1 && s.box_dofs != 6) return;
  const double share = pair_share(j, nlocal, newton_pair);
  const double d0 = delij[0], d1 = delij[1], d2 = delij[2];
  const double iso[1][3] = {{d0, d1, d2}};
  const double voigt[6][3] = {
      {d0, 0.0, 0.0},            {0.0, d1, 0.0},
      {0.0, 0.0, d2},            {0.0, 0.5 * d2, 0.5 * d1},
      {0.5 * d2, 0.0, 0.5 * d0}, {0.5 * d1, 0.5 * d0, 0.0}};
  const double(*strained)[3] = s.box_dofs == 1 ? iso : voigt;
  for (int a = 0; a < s.box_dofs; ++a) {
    double *row = s.box_row_ptr(static_cast<std::size_t>(a));
    const double *e = strained[a];
    for (std::size_t c = 0; c < n_desc; ++c)
      row[c] -= share * (fd(c, 0) * e[0] + fd(c, 1) * e[1] + fd(c, 2) * e[2]);
  }
}

/* Adds the rows of the ghost atoms to those of their owners, as LAMMPS adds
 * the forces on them, and leaves one row for each local atom. */
static void finish_capture(tadah::AdjointSnapshot &s, const Atom &atom)
{
  const std::size_t nlocal = static_cast<std::size_t>(atom.nlocal);
  if (s.n_atoms > nlocal) {
    std::unordered_map<tagint, std::size_t> owner;
    owner.reserve(nlocal);
    for (std::size_t k = 0; k < nlocal; ++k) owner[atom.tag[k]] = k;
    const std::size_t width = 3 * s.n_desc;
    for (std::size_t g = nlocal; g < s.n_atoms; ++g) {
      const double *from = s.row_ptr(g, 0);
      double *to = s.row_ptr(owner.at(atom.tag[g]), 0);
      for (std::size_t c = 0; c < width; ++c) to[c] += from[c];
    }
    s.keep_atoms(nlocal);
  }
  s.valid = true;
}

PairTadah::PairTadah(LAMMPS *lmp) : Pair(lmp)
{
  tadah::core::PeriodicTable::initialize();
  single_enable = 1; // 1 if single() method is implemented, 0 if missing
  restartinfo = 0; // 1 if pair style writes its settings to a restart
  one_coeff = 1; // 1 if only a pair_coeff * * command is allowed

  map = nullptr;
}

PairTadah::~PairTadah()
{
  if (allocated) {
    memory->destroy(setflag);
    memory->destroy(cutsq);
    //  delete[] map; // deleted elsewhere
  }
}
void PairTadah::compute_2b(int eflag, int vflag)
{
  // Works only for linear regression with two-body descriptor.
  // Assumes weights are "normalised" so we
  // do not need to normalise descriptors.
  // Works for both newton on or off.
  int i,j,ii,jj,jnum;
  double xtmp,ytmp,ztmp,fpair,ei;
  double rij_sq;
  int *ilist,*jlist,*numneigh,**firstneigh;

  ev_init(eflag,vflag);
  // The two-body descriptor: its radial tables under RADTABLES true.
  const tadah::models::D2_Base &d2b = lt->d2();

  double **x = atom->x;
  double **f = atom->f;

  int *type = atom->type;
  int nlocal = atom->nlocal;
  tadah::core::Vec3d delij;

  tadah::core::aed_type aed(lt->S.descriptor_size());
  tadah::core::fd_type fd(lt->S.descriptor_size());

  int inum = list->inum;
  ilist = list->ilist;
  numneigh = list->numneigh;
  firstneigh = list->firstneigh;
  int newton_pair = force->newton_pair;

  // IFT-adjoint snapshot setup. Default false ⇒ zero MD cost.
  const std::size_t n_desc = lt->S.descriptor_size();
  if (lt->capture_adjoint_state) {
    if (lt->aeds.cols() < static_cast<std::size_t>(nlocal)
        || lt->aeds.rows() < n_desc) {
      lt->aeds.resize(n_desc, nlocal);
    }
    lt->aeds.set_zero();
    if (lt->bias > 0) {
      for (int n = 0; n < nlocal; ++n) {
        const int k_b = lt->species_intercept_idx_per_type[type[n]-1];
        if (k_b >= 0) lt->aeds(k_b, n) = 1.0;
      }
    }
    start_capture(lmp, *lt);
  }

  for (ii = 0; ii < inum; ii++) {
    i = ilist[ii];
    xtmp = x[i][0];
    ytmp = x[i][1];
    ztmp = x[i][2];
    jlist = firstneigh[i];
    jnum = numneigh[i];

    int Zi = lt->Z[type[i]-1];
    for (jj = 0; jj < jnum; jj++) {
      j = jlist[jj];
      j &= NEIGHMASK;
      delij[0] = xtmp - x[j][0];
      delij[1] = ytmp - x[j][1];
      delij[2] = ztmp - x[j][2];
      rij_sq = delij[0]*delij[0] + delij[1]*delij[1] + delij[2]*delij[2];
      if (rij_sq == 0.0) refuse_coincident(i, j);

      if (rij_sq > lt->cutoff_max_sq) continue;

      aed.set_zero();
      fd.set_zero();  // Needed b/c _mJoin may skip parts of the vector

      int Zj = lt->Z[type[j]-1];
      double rij = sqrt(rij_sq);
      d2b.calc_all(Zi,Zj,rij,rij_sq,aed,fd);

      fpair = lt->model->fpredict(fd,aed,0)/rij;
      ei = lt->model->epredict(aed);

      f[i][0] += fpair*delij[0];
      f[i][1] += fpair*delij[1];
      f[i][2] += fpair*delij[2];

      if (newton_pair || j < nlocal) {
        f[j][0] -= fpair*delij[0];
        f[j][1] -= fpair*delij[1];
        f[j][2] -= fpair*delij[2];
      }

      if (evflag) ev_tally(i,j,nlocal,newton_pair,ei,
                           0.0,fpair,delij[0],delij[1],delij[2]);

      if (lt->capture_adjoint_state) {
        // The descriptor of the pair, whole in the column of i: the sum of
        // the columns is the derivative of the energy, a column alone is
        // not that of the energy of its atom.
        const double share = pair_share(j, nlocal, newton_pair);
        for (std::size_t c = 0; c < n_desc; ++c)
          lt->aeds(c, i) += share * aed(c);
        // fd(c,0) is the derivative along delij/rij.
        for (std::size_t c = 0; c < n_desc; ++c) {
          const double g = fd(c, 0) / rij;
          for (int k = 0; k < 3; ++k) fd(c, k) = g * delij[k];
        }
        capture_pair(lt->adjoint_snapshot, i, j, nlocal, newton_pair, fd,
                     delij);
      }
    }

    // Per-species intercept: precomputed in LammpsTadah::initialize().
    // bias_per_atom_type[type-1] is 0 when bias=0, NULL slots, or unmapped Z.
    if (lt->bias > 0) {
      const double ei_bias = lt->bias_per_atom_type[type[i]-1];
      if (eflag_atom)   eatom[i]  += ei_bias;
      if (eflag_global) eng_vdwl  += ei_bias;
    }
  }

  if (lt->capture_adjoint_state) finish_capture(lt->adjoint_snapshot, *atom);

  if (vflag_fdotr)  virial_fdotr_compute();
}
void PairTadah::compute_2b_mb_half(int eflag, int vflag)
{
  // Works for both D2 and DM descriptor with Linear models
  int i,j,ii,jj,jnum;
  double xtmp,ytmp,ztmp;
  double rij_sq;
  int *ilist,*jlist,*numneigh,**firstneigh;

  ev_init(eflag,vflag);
  // The two-body descriptor: its radial tables under RADTABLES true.
  const tadah::models::D2_Base &d2b = lt->d2();

  double **x = atom->x;
  double **f = atom->f;

  int *type = atom->type;
  int nlocal = atom->nlocal;
  tadah::core::Vec3d delij;

  int inum = list->inum;
  ilist = list->ilist;
  numneigh = list->numneigh;
  firstneigh = list->firstneigh;
  int newton_pair = force->newton_pair;

  tadah::core::fd_type fd(lt->S.descriptor_size());

  size_per_atom_arrays(*lt, atom->nmax);

  lt->rhos.set_zero();
  lt->aeds.set_zero();

  // The bias component of the atoms LAMMPS has, local and ghost: aeds has
  // atom->nmax columns, and atom->type is not set past nlocal + nghost.
  if (lt->bias > 0) {
    const int nall = nlocal + atom->nghost;
    for (int n=0; n<nall; ++n) {
      const int k = lt->species_intercept_idx_per_type[type[n]-1];
      if (k >= 0) lt->aeds(k, n) = 1.0;
    }
  }

  // IFT-adjoint snapshot setup. Default false ⇒ zero MD cost.
  if (lt->capture_adjoint_state) start_capture(lmp, *lt);

  // The two-body block of the descriptor, and the scratch of one pair term.
  const size_t b2b = lt->bias;
  const size_t e2b = b2b + d2b.size();
  tadah::core::aed_type &pair_aed = lt->pair_aed;

  for (ii = 0; ii < inum; ii++) {
    i = ilist[ii];
    xtmp = x[i][0];
    ytmp = x[i][1];
    ztmp = x[i][2];
    jlist = firstneigh[i];
    jnum = numneigh[i];

    int Zi = lt->Z[type[i]-1];
    for (jj = 0; jj < jnum; jj++) {
      j = jlist[jj];
      j &= NEIGHMASK;

      delij[0] = xtmp - x[j][0];
      delij[1] = ytmp - x[j][1];
      delij[2] = ztmp - x[j][2];
      rij_sq = delij[0]*delij[0] + delij[1]*delij[1] + delij[2]*delij[2];
      if (rij_sq == 0.0) refuse_coincident(i, j);

      if (rij_sq > lt->cutoff_max_sq) continue;
      double rij = sqrt(rij_sq);
      int Zj = lt->Z[type[j]-1];

      if (d2b.get_rcut() > rij) {
        if (Zi == Zj && (newton_pair || j < nlocal)) {
          // One species: the pair term of j is that of i; evaluated once,
          // added to both.
          for (size_t s = b2b; s < e2b; ++s) pair_aed(s) = 0.0;
          d2b.calc_aed(Zi,Zj,rij,rij_sq,pair_aed,0.5);
          for (size_t s = b2b; s < e2b; ++s) {
            lt->aeds(s,i) += pair_aed(s);
            lt->aeds(s,j) += pair_aed(s);
          }
        } else {
          d2b.calc_aed(Zi,Zj,rij,rij_sq,lt->aeds.col(i),0.5);

          if (newton_pair || j < nlocal) {
            d2b.calc_aed(Zj,Zi,rij,rij_sq,lt->aeds.col(j),0.5);
          }
        }
      }

      if (lt->S.dmb->get_rcut() > rij) {
        if (Zi == Zj && (newton_pair || j < nlocal)) {
          // One species: the density of j is that of i (radial), or that
          // one with the sign of each odd angular order; evaluated once,
          // added to both.
          lt->S.dmb->calc_rho_pair(Zi,rij,rij_sq,delij,lt->rhos.col(i),
                                   lt->rhos.col(j));
        } else {
          lt->S.dmb->calc_rho(Zi,Zj,rij,rij_sq,delij,lt->rhos.col(i));

          if (newton_pair || j < nlocal) {
            lt->S.dmb->calc_rho(Zj,Zi,rij,rij_sq,-delij,lt->rhos.col(j));
          }
        }
      }
    }
  }

  // Communicate and sum densities for EAM.
  // Also communicate 2b aeds if newton is on.
  if (comm_reverse && newton_pair) {
    comm->reverse_comm(this);
    //comm->reverse_comm_pair(this);
  }

  // compute AEFP for all eam-types
  // for EAM the derivative of embedding energy at each atom
  // is also computed here
  for (ii = 0; ii < inum; ii++) {
    i = ilist[ii];
    // we have to scale 2b energy by 0.5
    // we can't do it in the loop above because
    // if dummy cutoff is used or d2_eam with dm_eam
    // cutoff is ignored and that is the only way now to
    // introduce factor into 2b aed.
    // Hence we scale 2b part of descriptor by 0.5
    // before MB aed is calculated
    //lt->aeds.col(i)*=0.5; // TODO what about bias?
    // TODO above can be now fixed since addition of the new scalling factor

    lt->S.dmb->calc_aed(lt->rhos.col(i), lt->aeds.col(i));

    if (lt->norm)
      lt->model->norm.normalise(lt->aeds.col(i));

    double ei = lt->model->epredict(lt->aeds.col(i));
    if (eflag_atom) eatom[i] = ei;
    if (eflag_global) eng_vdwl += ei;
  }

  // communicate the derivative of the embedding function
  if (comm_forward)
    comm->forward_comm(this);

  for (ii = 0; ii < inum; ii++) {
    i = ilist[ii];

    xtmp = x[i][0];
    ytmp = x[i][1];
    ztmp = x[i][2];

    jlist = firstneigh[i];
    jnum = numneigh[i];
    int Zi = lt->Z[type[i]-1];
    for (jj = 0; jj < jnum; jj++) {
      j = jlist[jj];
      j &= NEIGHMASK;
      delij[0] = xtmp - x[j][0];
      delij[1] = ytmp - x[j][1];
      delij[2] = ztmp - x[j][2];
      rij_sq = delij[0]*delij[0] + delij[1]*delij[1] + delij[2]*delij[2];
      if (rij_sq > lt->cutoff_max_sq) continue;
      fd.set_zero();  // Needed b/c _mJoin may skip parts of the vector
      double rij = sqrt(rij_sq);
      int Zj = lt->Z[type[j]-1];

      if (d2b.get_rcut() > rij) {
        d2b.calc_dXijdri(Zi,Zj,rij,rij_sq,fd);
      }

      if (lt->S.dmb->get_rcut() > rij) {
        lt->S.dmb->calc_dXijdri_dXjidri(Zi,Zj,rij,rij_sq,delij,
                                        lt->rhos.col(i),lt->rhos.col(j),fd);
      }

      // copy 2b descriptors first and
      // scale all 2b components by delij/rij
      // this is inefficient but will do for now... TODO
      for(size_t s=lt->bias; s<d2b.size()+lt->bias; ++s) {
        fd(s,0) /= rij;
        fd(s,1) = fd(s,0);
        fd(s,2) = fd(s,0);
        fd(s,0) *= delij[0];
        fd(s,1) *= delij[1];
        fd(s,2) *= delij[2];
      }
      if (lt->norm)
        lt->model->norm.normalise(fd);

      tadah::core::Vec3d fij = lt->model->fpredict(fd,lt->aeds.col(i));

      f[i][0] += fij(0);
      f[i][1] += fij(1);
      f[i][2] += fij(2);

      if (newton_pair || j < nlocal) {
        f[j][0] -= fij(0);
        f[j][1] -= fij(1);
        f[j][2] -= fij(2);
      }

      if (evflag) ev_tally_xyz(i,j,nlocal,newton_pair,
                               0.0,0.0,fij(0),fij(1),fij(2),delij[0],delij[1],delij[2]);

      if (lt->capture_adjoint_state)
        capture_pair(lt->adjoint_snapshot, i, j, nlocal, newton_pair, fd,
                     delij);
    }
  }

  if (lt->capture_adjoint_state) finish_capture(lt->adjoint_snapshot, *atom);

  if (vflag_fdotr)  virial_fdotr_compute();

}

/* ---------------------------------------------------------------------- */
/* EAM-collapsed fast path.
 *
 * For a linear model E_i = w . aed_i, the radial 2b block collapses to a
 * scalar pair function phi(r) and an EAM-form mb block to F(rho_bar_i),
 * rho_bar_i = sum_j rho(r_ij), with phi and rho of each pair of elements
 * and one F. phi, rho and F are tables of polynomial segments (septic, or
 * cubic under `table cubic`; phi and rho on one grid, each 0 beyond its
 * cutoff, so that the pass of the forces evaluates both from one segment
 * index with no test of either cutoff) built in setup_eam_fastpath() by
 * sampling the descriptors' own routines and used inside their certified
 * ranges; outside a table's range the term is evaluated analytically
 * (tadah::collapse_phi_as / collapse_rho_ij_as / collapse_embed_as; F with
 * the descriptor's embedding reference). An atom's intercept energy (BIAS)
 * is added to its F. Structure mirrors pair_eam: pass 1 accumulates
 * rho_bar (reverse comm, 1 double), embedding per local atom (forward comm
 * of F', 1 double), pass 2 central pair forces. The public name dispatches
 * once on the order of the tables, on whether every type is one element
 * (One: the tables of that element pair, read from locals) and on whether
 * phi and rho lie on grids of their own (Split, cutoffs far apart:
 * tadah::eam_own_grids; the pass of the forces then reads each inside
 * its own cutoff).                                                      */
void PairTadah::compute_2b_mb_half_eamfast(int eflag, int vflag)
{
  using tadah::TableOrder;
  const bool one = lt->eam_element >= 0;
  const bool split = tadah::eam_own_grids(lt->eam_tables);
  const bool septic =
      lt->eam_tables.pairs.front().phi.order == TableOrder::Septic;
  if (septic) dispatch_eamfast<TableOrder::Septic>(one, split, eflag, vflag);
  else dispatch_eamfast<TableOrder::Cubic>(one, split, eflag, vflag);
}

template <tadah::TableOrder O>
void PairTadah::dispatch_eamfast(bool one, bool split, int eflag, int vflag)
{
  if (one) {
    if (split) compute_2b_mb_half_eamfast_as<O, true, true>(eflag, vflag);
    else compute_2b_mb_half_eamfast_as<O, true, false>(eflag, vflag);
  } else {
    if (split) compute_2b_mb_half_eamfast_as<O, false, true>(eflag, vflag);
    else compute_2b_mb_half_eamfast_as<O, false, false>(eflag, vflag);
  }
}

template <tadah::TableOrder O, bool One, bool Split>
void PairTadah::compute_2b_mb_half_eamfast_as(int eflag, int vflag)
{
  int i,j,ii,jj,jnum;
  double xtmp,ytmp,ztmp,delx,dely,delz;
  double rij_sq;
  int *ilist,*jlist,*numneigh,**firstneigh;

  ev_init(eflag,vflag);

  double **x = atom->x;
  double **f = atom->f;
  int *type = atom->type;
  int nlocal = atom->nlocal;
  int newton_pair = force->newton_pair;

  int inum = list->inum;
  ilist = list->ilist;
  numneigh = list->numneigh;
  firstneigh = list->firstneigh;

  const tadah::EamCollapseTables &T = lt->eam_tables;
  tadah::CollapseScratch &scratch = lt->eam_scratch;
  /* The blocks of a segment: rho and phi for a pair of one element
   * (tadah::collapse_detail::fuse_segments), any number for several, one
   * for tables on grids of their own (Split). */
  constexpr int NB = Split ? 1 : One ? 2 : 0;
  const double rc_rho = T.pairs.front().rho.rmax;
  /* phi and rho share one grid up to the longer cutoff, where the pass of
   * the forces stops; each is exactly 0 beyond its own cutoff (unless
   * Split). */
  const double rc_phi = T.pairs.front().phi.rmax;
  const double rc_tab = std::max(rc_phi, rc_rho);
  const double rc_force_sq = std::min(lt->cutoff_max_sq, rc_tab * rc_tab);
  /* Split: each table on its own grid, read inside its own cutoff */
  const double rc_phi_sq = rc_phi * rc_phi;
  const double rc_rho_sq = rc_rho * rc_rho;
  /* One element: its pair's tables, copied into a local; several: those
   * of each pair of types. */
  const tadah::EamPairRef one =
      One ? tadah::pair_ref(T, lt->eam_element, lt->eam_element)
          : tadah::EamPairRef{};
  const tadah::EamPairRef *refs = lt->eam_type_pairs.data();
  const int tstride = atom->ntypes + 1;
  const double *bias = lt->bias_per_atom_type.data();
  const bool has_bias = lt->bias > 0;

  const int ntotal = nlocal + atom->nghost;
  if ((int)lt->eam_rho_bar.size() < atom->nmax) {
    lt->eam_rho_bar.resize(atom->nmax);
    lt->eam_fp.resize(atom->nmax);
  }
  std::fill_n(lt->eam_rho_bar.begin(), ntotal, 0.0);

  // pass 1: accumulate rho_bar
  for (ii = 0; ii < inum; ii++) {
    i = ilist[ii];
    xtmp = x[i][0]; ytmp = x[i][1]; ztmp = x[i][2];
    jlist = firstneigh[i];
    jnum = numneigh[i];
    const tadah::EamPairRef *row = One ? nullptr : refs + type[i]*tstride;
    for (jj = 0; jj < jnum; jj++) {
      j = jlist[jj];
      j &= NEIGHMASK;
      delx = xtmp - x[j][0];
      dely = ytmp - x[j][1];
      delz = ztmp - x[j][2];
      rij_sq = delx*delx + dely*dely + delz*delz;
      if (rij_sq == 0.0) refuse_coincident(i, j);
      if (rij_sq >= rc_rho*rc_rho) continue;
      const double rij = sqrt(rij_sq);
      const tadah::EamPairRef &P = One ? one : row[type[j]];
      double rho_r, rhop_unused;
      if (One || !(newton_pair || j < nlocal)) {
        tadah::collapse_rho_ij_as<O, NB>(P, lt->S, rij, rho_r,
                                         rhop_unused);
        lt->eam_rho_bar[i] += rho_r;
        if (newton_pair || j < nlocal) lt->eam_rho_bar[j] += rho_r;
      } else {
        double rho_ji, rhop_ji_unused;
        tadah::collapse_rho_both_as<O, NB>(P, lt->S, rij, rho_r,
                                           rhop_unused, rho_ji,
                                           rhop_ji_unused);
        lt->eam_rho_bar[i] += rho_r;
        lt->eam_rho_bar[j] += rho_ji;
      }
    }
  }

  if (newton_pair) comm->reverse_comm(this);

  // embedding: F, F' per local atom (the table inside its certified
  // range, analytic outside it), and the atom's intercept energy
  for (ii = 0; ii < inum; ii++) {
    i = ilist[ii];
    double F, Fp;
    tadah::collapse_embed_as<O>(T, lt->S, lt->eam_rho_bar[i], F, Fp);
    lt->eam_fp[i] = Fp;
    if (has_bias) F += bias[type[i]-1];
    if (eflag_global) eng_vdwl += F;
    if (eflag_atom) eatom[i] += F;
  }

  comm->forward_comm(this);

  // pass 2: central pair forces (phi and rho from one segment index inside
  // their certified ranges, analytic below them)
  for (ii = 0; ii < inum; ii++) {
    i = ilist[ii];
    xtmp = x[i][0]; ytmp = x[i][1]; ztmp = x[i][2];
    jlist = firstneigh[i];
    jnum = numneigh[i];
    const tadah::EamPairRef *row = One ? nullptr : refs + type[i]*tstride;
    for (jj = 0; jj < jnum; jj++) {
      j = jlist[jj];
      j &= NEIGHMASK;
      delx = xtmp - x[j][0];
      dely = ytmp - x[j][1];
      delz = ztmp - x[j][2];
      rij_sq = delx*delx + dely*dely + delz*delz;
      if (rij_sq >= rc_force_sq) continue;
      const double rij = sqrt(rij_sq);
      const tadah::EamPairRef &P = One ? one : row[type[j]];

      double phi, phip, rv, rhop, psip;
      if (Split) {
        phi = phip = 0.0;
        if (rij_sq < rc_phi_sq)
          tadah::collapse_phi_as<O, NB>(P, lt->S, T.w, rij, scratch, phi,
                                        phip);
        psip = phip;
        if (rij_sq < rc_rho_sq) {
          if (One) {
            tadah::collapse_rho_ij_as<O, NB>(P, lt->S, rij, rv, rhop);
            psip += (lt->eam_fp[i] + lt->eam_fp[j]) * rhop;
          } else {
            double rv_ji, rhop_ji;
            tadah::collapse_rho_both_as<O, NB>(P, lt->S, rij, rv, rhop,
                                               rv_ji, rhop_ji);
            psip += lt->eam_fp[i] * rhop + lt->eam_fp[j] * rhop_ji;
          }
        }
      } else if (One) {
        tadah::collapse_phi_rho_as<O, NB>(P, lt->S, T.w, rij, scratch, phi,
                                          phip, rv, rhop);
        psip = phip + (lt->eam_fp[i] + lt->eam_fp[j]) * rhop;
      } else {
        double rv_ji, rhop_ji;
        tadah::collapse_phi_rho_both_as<O, NB>(P, lt->S, T.w, rij, scratch,
                                               phi, phip, rv, rhop, rv_ji,
                                               rhop_ji);
        psip = phip + lt->eam_fp[i] * rhop + lt->eam_fp[j] * rhop_ji;
      }
      const double fpair = -psip / rij;

      f[i][0] += delx*fpair;
      f[i][1] += dely*fpair;
      f[i][2] += delz*fpair;
      if (newton_pair || j < nlocal) {
        f[j][0] -= delx*fpair;
        f[j][1] -= dely*fpair;
        f[j][2] -= delz*fpair;
      }

      if (evflag) ev_tally(i,j,nlocal,newton_pair,
                           phi,0.0,fpair,delx,dely,delz);
    }
  }

  if (vflag_fdotr) virial_fdotr_compute();
}

/* Pair-collapsed fast path (pure 2b, INITMB false): compute_2b with the
 * per-pair descriptor recompute + weight dot products replaced by a single
 * table lookup, phi(r) and phi'(r) from the same segment, inside the
 * table's certified range; below it the pair term is evaluated
 * analytically (tadah::collapse_phi_as). The degenerate F==0, rho==0 EAM
 * collapse: one half-list pass, no ghost comm; an atom's intercept energy
 * (BIAS) is tallied per local atom. Adjoint capture is routed to
 * compute_2b in compute() (safe: neither kernel does pair comm). */
void PairTadah::compute_2b_fast(int eflag, int vflag)
{
  using tadah::TableOrder;
  const bool one = lt->eam_element >= 0;
  if (lt->eam_tables.pairs.front().phi.order == TableOrder::Septic) {
    if (one) compute_2b_fast_as<TableOrder::Septic, true>(eflag, vflag);
    else compute_2b_fast_as<TableOrder::Septic, false>(eflag, vflag);
  } else {
    if (one) compute_2b_fast_as<TableOrder::Cubic, true>(eflag, vflag);
    else compute_2b_fast_as<TableOrder::Cubic, false>(eflag, vflag);
  }
}

template <tadah::TableOrder O, bool One>
void PairTadah::compute_2b_fast_as(int eflag, int vflag)
{
  int i,j,ii,jj,jnum;
  double xtmp,ytmp,ztmp,delx,dely,delz;
  double rij_sq;
  int *ilist,*jlist,*numneigh,**firstneigh;

  ev_init(eflag,vflag);

  double **x = atom->x;
  double **f = atom->f;
  int *type = atom->type;
  int nlocal = atom->nlocal;
  int newton_pair = force->newton_pair;

  int inum = list->inum;
  ilist = list->ilist;
  numneigh = list->numneigh;
  firstneigh = list->firstneigh;

  const tadah::EamCollapseTables &T = lt->eam_tables;
  tadah::CollapseScratch &scratch = lt->eam_scratch;
  /* The table stands in for r < rc (its top node is the limit from below);
   * at r == rc a cutoff such as Cut_Dummy is already 0, so skip it. */
  const double rc_phi = T.pairs.front().phi.rmax;
  const double rc_phi_sq = rc_phi * rc_phi;
  const tadah::EamPairRef one =
      One ? tadah::pair_ref(T, lt->eam_element, lt->eam_element)
          : tadah::EamPairRef{};
  const tadah::EamPairRef *refs = lt->eam_type_pairs.data();
  const int tstride = atom->ntypes + 1;

  for (ii = 0; ii < inum; ii++) {
    i = ilist[ii];
    xtmp = x[i][0]; ytmp = x[i][1]; ztmp = x[i][2];
    jlist = firstneigh[i];
    jnum = numneigh[i];
    const tadah::EamPairRef *row = One ? nullptr : refs + type[i]*tstride;
    for (jj = 0; jj < jnum; jj++) {
      j = jlist[jj];
      j &= NEIGHMASK;
      delx = xtmp - x[j][0];
      dely = ytmp - x[j][1];
      delz = ztmp - x[j][2];
      rij_sq = delx*delx + dely*dely + delz*delz;
      if (rij_sq == 0.0) refuse_coincident(i, j);
      if (rij_sq > lt->cutoff_max_sq || rij_sq >= rc_phi_sq) continue;
      const double rij = sqrt(rij_sq);
      const tadah::EamPairRef &P = One ? one : row[type[j]];

      double phi, phip;
      tadah::collapse_phi_as<O, 1>(P, lt->S, T.w, rij, scratch, phi,
                                   phip);   // one block: phi
      const double fpair = -phip / rij;

      f[i][0] += delx*fpair;
      f[i][1] += dely*fpair;
      f[i][2] += delz*fpair;
      if (newton_pair || j < nlocal) {
        f[j][0] -= delx*fpair;
        f[j][1] -= dely*fpair;
        f[j][2] -= delz*fpair;
      }

      if (evflag) ev_tally(i,j,nlocal,newton_pair,
                           phi,0.0,fpair,delx,dely,delz);
    }
  }

  // The intercept energy of each local atom (BIAS), as compute_2b adds it.
  if (lt->bias > 0 && (eflag_global || eflag_atom)) {
    for (ii = 0; ii < inum; ii++) {
      i = ilist[ii];
      const double ei_bias = lt->bias_per_atom_type[type[i]-1];
      if (eflag_atom)   eatom[i]  += ei_bias;
      if (eflag_global) eng_vdwl  += ei_bias;
    }
  }

  if (vflag_fdotr) virial_fdotr_compute();
}

void PairTadah::compute_2b_mb_full(int eflag, int vflag)
{
  int i,j,ii,jj,jnum;
  double xtmp,ytmp,ztmp;
  double rij_sq;
  int *ilist,*jlist,*numneigh,**firstneigh;

  // A non-linear model: refused (init_style() too, for a capture asked for
  // before the run).
  if (lt->capture_adjoint_state) require_capture_possible(lmp, *lt);

  ev_init(eflag,vflag);
  // The two-body descriptor: its radial tables under RADTABLES true.
  const tadah::models::D2_Base &d2b = lt->d2();

  double **x = atom->x;
  double **f = atom->f;

  int *type = atom->type;
  int nlocal = atom->nlocal;
  tadah::core::Vec3d delij;

  int inum = list->inum;
  ilist = list->ilist;
  numneigh = list->numneigh;
  firstneigh = list->firstneigh;
  int newton_pair = force->newton_pair;

  // fpsize x 3-directions
  const size_t dsize = lt->S.descriptor_size();
  tadah::core::fd_type fd(dsize);
  // The gradient of the energy of atom i with respect to its descriptor.
  tadah::core::aed_type gi(dsize);

  size_per_atom_arrays(*lt, atom->nmax);

  lt->rhos.set_zero();
  lt->aeds.set_zero();
  // The bias component of the atoms LAMMPS has, local and ghost: aeds has
  // atom->nmax columns, and atom->type is not set past nlocal + nghost.
  if (lt->bias > 0) {
    const int nall = nlocal + atom->nghost;
    for (int n=0; n<nall; ++n) {
      const int k = lt->species_intercept_idx_per_type[type[n]-1];
      if (k >= 0) lt->aeds(k, n) = 1.0;
    }
  }

  for (ii = 0; ii < inum; ii++) {
    i = ilist[ii];
    xtmp = x[i][0];
    ytmp = x[i][1];
    ztmp = x[i][2];
    jlist = firstneigh[i];
    jnum = numneigh[i];

    double Zi = lt->Z[type[i]-1];
    for (jj = 0; jj < jnum; jj++) {
      j = jlist[jj];
      j &= NEIGHMASK;
      delij[0] = xtmp - x[j][0];
      delij[1] = ytmp - x[j][1];
      delij[2] = ztmp - x[j][2];
      rij_sq = delij[0]*delij[0] + delij[1]*delij[1] + delij[2]*delij[2];
      if (rij_sq == 0.0) refuse_coincident(i, j);

      if (rij_sq > lt->cutoff_max_sq) continue;
      double rij = sqrt(rij_sq);
      double Zj = lt->Z[type[j]-1];

      if (d2b.get_rcut() > rij) {
        d2b.calc_aed(Zi,Zj,rij,rij_sq,lt->aeds.col(i),0.5);
      }

      if (lt->S.dmb->get_rcut() > rij) {
        lt->S.dmb->calc_rho(Zi,Zj,rij,rij_sq,delij,lt->rhos.col(i));
      }
    }

    // Compute B_i
    // EAM computes the derivative of the embedding energy at each atom.
    // ML descriptors compute equivalent dEi/dBi
    lt->S.dmb->calc_aed(lt->rhos.col(i), lt->aeds.col(i));

    if (lt->norm)
      lt->model->norm.normalise(lt->aeds.col(i));

    double ei = lt->model->epredict(lt->aeds.col(i));
    if (eflag_atom) eatom[i] = ei;
    if (eflag_global) eng_vdwl += ei;
  }

  // communicate the derivative of the embedding function
  // if (comm_forward)
  //   comm->forward_comm(this);

  // The two-body block of the descriptor.
  const size_t b2b = lt->bias;
  const size_t e2b = b2b + d2b.size();

  for (ii = 0; ii < inum; ii++) {
    i = ilist[ii];

    xtmp = x[i][0];
    ytmp = x[i][1];
    ztmp = x[i][2];

    jlist = firstneigh[i];
    jnum = numneigh[i];
    int Zi = lt->Z[type[i]-1];

    // The gradient of E_i with respect to the descriptor, once per atom:
    // the force of each pair below is its contraction with the pair's
    // force descriptor, which the model's fpredict() would recompute from
    // every basis vector. Under NORM the force descriptors are divided by
    // the standard deviations, so the gradient that contracts the raw
    // ones is divided by them.
    lt->model->egradient(lt->aeds.col(i), gi);
    if (lt->norm)
      for (size_t c = lt->model->norm.bias; c < dsize; ++c)
        gi[c] /= lt->model->norm.std_dev[c];

    for (jj = 0; jj < jnum; jj++) {
      j = jlist[jj];
      j &= NEIGHMASK;
      delij[0] = xtmp - x[j][0];
      delij[1] = ytmp - x[j][1];
      delij[2] = ztmp - x[j][2];
      rij_sq = delij[0]*delij[0] + delij[1]*delij[1] + delij[2]*delij[2];
      if (rij_sq > lt->cutoff_max_sq) continue;
      fd.set_zero();  // Needed b/c _mJoin may skip parts of the vector
      double rij = sqrt(rij_sq);
      int Zj = lt->Z[type[j]-1];

      if (d2b.get_rcut() > rij) {
        d2b.calc_dXijdri(Zi,Zj,rij,rij_sq,fd,0.5);
      }

      if (lt->S.dmb->get_rcut() > rij) {
        lt->S.dmb->calc_dXijdri(Zi,Zj,rij,rij_sq,delij,lt->rhos.col(i),fd);
      }

      // The force of the pair, -grad_i . fd: the two-body rows of fd hold
      // dX/drij (direction 0), along delij/rij; the many-body rows hold
      // the three directions.
      double s2b = 0.0;
      for (size_t s = b2b; s < e2b; ++s) s2b += gi[s]*fd(s,0);
      s2b /= rij;
      tadah::core::Vec3d fij;
      for (int k = 0; k < 3; ++k) {
        double smb = 0.0;
        for (size_t c = e2b; c < dsize; ++c) smb += gi[c]*fd(c,k);
        fij[k] = -(s2b*delij[k] + smb);
      }

      f[i][0] += fij(0);
      f[i][1] += fij(1);
      f[i][2] += fij(2);

      f[j][0] -= fij(0);
      f[j][1] -= fij(1);
      f[j][2] -= fij(2);

      if (evflag) ev_tally_xyz(i,j,nlocal,newton_pair,
                               0.0,0.0,fij(0),fij(1),fij(2),delij[0],delij[1],delij[2]);
    }
  }

  if (vflag_fdotr)  virial_fdotr_compute();

}
/* The other atoms of each local atom's molecule: the atoms it is bonded to
 * within three bonds (its special list), or, for an atom without bonds, the
 * atoms of its neighbour list that have its molecule ID. Their IDs are kept
 * per atom and sent to the ghost atoms, so that the molecule of any atom
 * is found by atom ID (atom->map) and not by distance. */
void PairTadah::find_molecule_partners()
{
  const tadah::MoleculeKind &kind = mpair_->kind();
  const int ns = kind.nsites();
  const int nm = ns - 1;
  const std::size_t need = static_cast<std::size_t>(atom->nmax) * nm;
  if (mol_partner_.size() < need) mol_partner_.resize(need);
  std::fill(mol_partner_.begin(), mol_partner_.end(), 0);

  tagint *tag = atom->tag;
  tagint *molecule = atom->molecule_flag ? atom->molecule : nullptr;
  const bool bonds = atom->molecular == Atom::MOLECULAR;
  std::vector<tagint> found;
  for (int ii = 0; ii < list->inum; ++ii) {
    const int i = list->ilist[ii];
    tagint *p = &mol_partner_[static_cast<std::size_t>(i) * nm];
    found.clear();
    if (bonds && atom->nspecial[i][2] > 0) {
      const int n = atom->nspecial[i][2];
      if (n != nm)
        error->one(FLERR, "pair tadah: atom ID {} is bonded to {} atom(s) "
                   "within three bonds; a {} of this potential has {} atoms",
                   tag[i], n, kind.name(), ns);
      for (int q = 0; q < nm; ++q) {
        const tagint t = atom->special[i][q];
        const int j = atom->map(t);
        if (molecule && j >= 0 && molecule[j] != molecule[i])
          error->one(FLERR, "pair tadah: the bonded atom IDs {} and {} have "
                     "different molecule IDs ({} and {})", tag[i], t,
                     molecule[i], molecule[j]);
        found.push_back(t);
      }
    } else if (molecule && molecule[i] != 0) {
      const int *jlist = list->firstneigh[i];
      const int jnum = list->numneigh[i];
      for (int jj = 0; jj < jnum; ++jj) {
        const int j = jlist[jj] & NEIGHMASK;
        if (molecule[j] == molecule[i] && tag[j] != tag[i] &&
            std::find(found.begin(), found.end(), tag[j]) == found.end())
          found.push_back(tag[j]);
      }
      if (static_cast<int>(found.size()) != nm)
        error->one(FLERR, "pair tadah: atom ID {} has no bond, and {} other "
                   "atom(s) within the cutoff have its molecule ID {}; a {} "
                   "of this potential has {} atoms", tag[i], found.size(),
                   molecule[i], kind.name(), ns);
    } else {
      error->one(FLERR, "pair tadah: atom ID {} has no bond and no molecule "
                 "ID; the atoms of a molecule of this potential are found "
                 "from their bonds or their molecule ID", tag[i]);
    }
    std::sort(found.begin(), found.end());
    std::copy(found.begin(), found.end(), p);
  }
  comm->forward_comm(this);
  mol_partners_found_ = true;
}

/* The most atoms of one molecule (the scratch of molecule_image()). */
static constexpr int kMaxMoleculeSites = 16;

void PairTadah::molecule_image(int k, int *sites)
{
  const tadah::MoleculeKind &kind = mpair_->kind();
  const int ns = kind.nsites();
  const int nm = ns - 1;
  tagint *tag = atom->tag;
  sites[0] = k;
  for (int q = 0; q < nm; ++q) {
    const tagint t = mol_partner_[static_cast<std::size_t>(k) * nm + q];
    const int j = atom->map(t);
    if (j < 0)
      error->one(FLERR, "pair tadah: atom ID {} of the molecule of atom ID {} "
                 "is not on this processor, as a local or a ghost atom (ghost "
                 "cutoff {} A)", t, tag[k], comm->get_comm_cutoff());
    sites[q + 1] = domain->closest_image(k, j);
  }
  for (int a = 1; a < ns; ++a)   // in the order of the atom IDs
    for (int b = a; b > 0 && tag[sites[b]] < tag[sites[b - 1]]; --b)
      std::swap(sites[b], sites[b - 1]);

  double xm[3 * kMaxMoleculeSites];
  for (int s = 0; s < ns; ++s)
    for (int d = 0; d < 3; ++d) xm[3 * s + d] = atom->x[sites[s]][d];
  const std::string why = kind.check(xm);
  if (!why.empty()) {
    std::string ids;
    for (int s = 0; s < ns; ++s)
      ids += (s ? " " : "") + std::to_string(tag[sites[s]]);
    error->one(FLERR, "pair tadah: the {} of atom IDs {}: {}", kind.name(),
               ids, why);
  }
}

/* Whether the periodic image @p xj of the atom at @p xi lies on the positive
 * side, in the order z, y, x of the components of xj - xi: of the two
 * images of a molecule at +n and -n box vectors exactly one is. */
static bool positive_image(const double *xj, const double *xi)
{
  const double tol = 1e-3;
  const double d[3] = {xj[0] - xi[0], xj[1] - xi[1], xj[2] - xi[2]};
  if (std::fabs(d[2]) > tol) return d[2] > 0.0;
  if (std::fabs(d[1]) > tol) return d[1] > 0.0;
  return d[0] > 0.0;
}

/* With newton pair on, whether the pair of the molecules whose first atoms
 * have the IDs @p ta (at @p xi, local) and @p tb (at @p xj) is evaluated
 * from the first: from one of the two, chosen by the parity of ta + tb as
 * LAMMPS chooses the owner of a pair in a half neighbour list (so that the
 * processors share the pairs, whatever the order of the IDs), and for a
 * molecule and its own periodic image (ta == tb) from the image on the
 * positive side. */
static bool evaluated_from_first(tagint ta, tagint tb, const double *xj,
                                 const double *xi)
{
  if (ta == tb) return positive_image(xj, xi);
  const bool odd = (ta + tb) % 2 != 0;
  return ta < tb ? odd : !odd;
}

void PairTadah::compute_molecular_pairs(int eflag, int vflag)
{
  ev_init(eflag, vflag);

  // The adjoint (tadah hpo's analytic gradient) has no DIMER form: the
  // snapshot is left empty with valid=false, and the host takes finite
  // differences instead.
  if (lt->capture_adjoint_state)
    lt->adjoint_snapshot.reset(static_cast<std::size_t>(atom->nlocal),
                               lt->S.descriptor_size());

  // After every neighbour-list build (ago 0), when the ghost atoms are new.
  if (neighbor->ago == 0 || !mol_partners_found_) find_molecule_partners();

  const tadah::MoleculeKind &kind = mpair_->kind();
  const auto &pairs = mpair_->site_pairs();
  const int ns = kind.nsites();
  const int nm = ns - 1;
  const double rc = mpair_->rcut_centre();
  const double rc_sq = rc * rc;
  const double rs = mpair_->rcut_site();
  const double rs_sq = rs * rs;

  double **x = atom->x;
  double **f = atom->f;
  tagint *tag = atom->tag;
  int *type = atom->type;
  const int nlocal = atom->nlocal;
  const int nall = nlocal + atom->nghost;
  int *sites = mol_sites_.data();
  int *sA = sites;
  int *sB = sites + ns;
  double *xs = mol_x_.data();
  double *e = mol_e_.data();
  double *fp = mol_f_.data();
  int *ty = mol_type_.data();

  /* Every pair of molecules is evaluated once, and its forces, energies and
   * virial go to its atoms, ghosts included. With newton on (pair or bond)
   * LAMMPS clears the ghosts' forces, energies and virials and sums them on
   * their owners; with newton off this pair style does both. */
  const bool own_reverse = !force->newton;
  if (own_reverse) {
    for (int k = nlocal; k < nall; ++k) f[k][0] = f[k][1] = f[k][2] = 0.0;
    if (eflag_atom)
      for (int k = nlocal; k < nall; ++k) eatom[k] = 0.0;
    if (vflag_atom)
      for (int k = nlocal; k < nall; ++k)
        for (int c = 0; c < 6; ++c) vatom[k][c] = 0.0;
  }

  // The atom of a molecule with the lowest ID, of which each image of the
  // molecule has one in a neighbour list.
  auto first_of_molecule = [&](int j) {
    const tagint *p = &mol_partner_[static_cast<std::size_t>(j) * nm];
    for (int q = 0; q < nm; ++q)
      if (p[q] < tag[j]) return false;
    return true;
  };

  // Each molecule A from its first atom, on the processor that owns it.
  for (int ii = 0; ii < list->inum; ++ii) {
    const int i = list->ilist[ii];
    if (!first_of_molecule(i)) continue;
    molecule_image(i, sA);
    for (int s = 0; s < ns; ++s)
      for (int d = 0; d < 3; ++d) xs[3 * s + d] = x[sA[s]][d];
    double ca[3], cb[3];
    kind.centre(xs, ca);

    // Each image of each other molecule B from its first atom j.
    const int *jlist = list->firstneigh[i];
    const int jnum = list->numneigh[i];
    for (int jj = 0; jj < jnum; ++jj) {
      const int j = jlist[jj] & NEIGHMASK;
      if (!first_of_molecule(j)) continue;
      bool in_a = false;
      for (int s = 1; s < ns; ++s) in_a = in_a || sA[s] == j;
      if (in_a) continue;
      if (!evaluated_from_first(tag[i], tag[j], x[j], x[i])) continue;
      const double dx = x[i][0] - x[j][0];
      const double dy = x[i][1] - x[j][1];
      const double dz = x[i][2] - x[j][2];
      if (dx * dx + dy * dy + dz * dz > rs_sq) continue;

      molecule_image(j, sB);
      for (int s = 0; s < ns; ++s)
        for (int d = 0; d < 3; ++d) xs[3 * (ns + s) + d] = x[sB[s]][d];
      kind.centre(xs + 3 * ns, cb);
      const double c[3] = {ca[0] - cb[0], ca[1] - cb[1], ca[2] - cb[2]};
      if (c[0] * c[0] + c[1] * c[1] + c[2] * c[2] > rc_sq) continue;

      for (int s = 0; s < 2 * ns; ++s) ty[s] = type[sites[s]];
      if (!mpair_->compute(xs, ty, e, fp)) {
        for (const auto &p : pairs) {
          const double *a = xs + 3 * p.first;
          const double *b = xs + 3 * p.second;
          if (a[0] == b[0] && a[1] == b[1] && a[2] == b[2])
            refuse_coincident(sites[p.first], sites[p.second]);
        }
        refuse_coincident(sites[0], sites[ns]);
      }

      for (int s = 0; s < 2 * ns; ++s) {
        if (eflag_global) eng_vdwl += e[s];
        if (eflag_atom) eatom[sites[s]] += e[s];
      }
      for (std::size_t p = 0; p < pairs.size(); ++p) {
        const int ia = sites[pairs[p].first];
        const int ib = sites[pairs[p].second];
        const double *F = fp + 3 * p;
        for (int d = 0; d < 3; ++d) {
          f[ia][d] += F[d];
          f[ib][d] -= F[d];
        }
        if (vflag_either) {
          const double *xa = xs + 3 * pairs[p].first;
          const double *xb = xs + 3 * pairs[p].second;
          const double del[3] = {xa[0] - xb[0], xa[1] - xb[1], xa[2] - xb[2]};
          const double v[6] = {del[0] * F[0], del[1] * F[1], del[2] * F[2],
                               del[0] * F[1], del[0] * F[2], del[1] * F[2]};
          // The pair's virial, half to each of its atoms (Pair::ev_tally_xyz).
          if (vflag_global)
            for (int k = 0; k < 6; ++k) virial[k] += v[k];
          if (vflag_atom)
            for (int k = 0; k < 6; ++k) {
              vatom[ia][k] += 0.5 * v[k];
              vatom[ib][k] += 0.5 * v[k];
            }
        }
      }
    }
  }

  if (own_reverse) comm->reverse_comm(this);
}

void PairTadah::compute(int eflag, int vflag)
  // REQUIRED
{
  /* The kernel of the potential's model of pairs of molecules, when
   * pair_coeff chose one (make_molecular_pair_model), whatever its keys. */
  if (lt->dimer && !mpair_)
    error->all(FLERR, "pair_style tadah: the DIMER potential was not "
               "set up by a pair_coeff command");
  if (mpair_) {
    compute_molecular_pairs(eflag, vflag);
  } else if (lt->eam_fast) {
    if (lt->capture_adjoint_state) {
      /* MB: falling back to the generic kernel here would silently corrupt
       * the reverse/forward comm (sizes were set to the fast path's 1 double
       * in coeff), and the collapsed path never forms the per-pair
       * descriptor vectors the adjoint needs — hard error instead.
       * Pure 2b: the generic kernel IS safe — neither kernel does pair comm
       * (widths are 0) and compute_2b forms the descriptor vectors. */
      if (lt->initmb)
        error->one(FLERR, "pair_tadah: adjoint capture is incompatible with the "
                          "EAM fast path; set EAMFAST false in the potential");
      compute_2b(eflag, vflag);
    } else if (lt->initmb) {
      compute_2b_mb_half_eamfast(eflag, vflag);
    } else {
      compute_2b_fast(eflag, vflag);
    }
  } else if (lt->linear && lt->initmb) {
    compute_2b_mb_half(eflag, vflag);
  } else if (lt->linear /*&& !lt->initmb*/) {
    compute_2b(eflag, vflag);
  } else {
    compute_2b_mb_full(eflag, vflag);
  }
  /* The fixed baseline (CORE lines): the EAM kernels have it in their pair
   * tables; every other kernel leaves it to this pass. */
  if (!lt->core.empty() && !(lt->eam_fast && !lt->capture_adjoint_state))
    compute_core(eflag, vflag);
}

/* The energy, forces and virial of the fixed baseline: each pair of atoms
 * of a pair of types with a term (LammpsTadah::core_types) closer than its
 * r2. The half list of a linear model holds each pair once, and the pass
 * tallies it as the linear kernels do (newton on or off); the full list of
 * the other models holds a pair at both atoms, and each visit adds the
 * force on its first atom and half the energy and virial (ev_tally_full).
 * The kernel has tallied the F.r virial of its own forces already
 * (virial_fdotr_compute): under it, the pass adds its pair virial to the
 * global one itself. */
void PairTadah::compute_core(int /*eflag*/, int vflag)
{
  /* The kernel's virial_fdotr_compute() has cleared vflag_fdotr: whether it
   * ran follows from the flags it was given (Pair::ev_setup). */
  const bool fdotr =
      (vflag & VIRIAL_FDOTR) != 0 && no_virial_fdotr_compute == 0;
  double **x = atom->x;
  double **f = atom->f;
  const int *type = atom->type;
  const int nlocal = atom->nlocal;
  const int newton_pair = force->newton_pair;
  const std::size_t n = static_cast<std::size_t>(atom->ntypes) + 1;
  const bool half = lt->linear;
  const int inum = list->inum;
  const int *ilist = list->ilist;
  const int *numneigh = list->numneigh;
  int **firstneigh = list->firstneigh;
  for (int ii = 0; ii < inum; ++ii) {
    const int i = ilist[ii];
    const std::size_t ti = static_cast<std::size_t>(type[i]) * n;
    const int *jlist = firstneigh[i];
    for (int jj = 0; jj < numneigh[i]; ++jj) {
      const int j = jlist[jj] & NEIGHMASK;
      const tadah::models::BaselineTerm *t = lt->core_types[ti + type[j]];
      if (!t) continue;
      const double delx = x[i][0] - x[j][0];
      const double dely = x[i][1] - x[j][1];
      const double delz = x[i][2] - x[j][2];
      const double rsq = delx * delx + dely * dely + delz * delz;
      if (rsq >= t->r2 * t->r2) continue;
      if (rsq == 0.0) refuse_coincident(i, j);
      const double r = std::sqrt(rsq);
      double v = 0.0, dv = 0.0;
      t->eval(r, v, dv);
      const double fpair = -dv / r;
      f[i][0] += delx * fpair;
      f[i][1] += dely * fpair;
      f[i][2] += delz * fpair;
      double share = 0.5;
      if (half) {
        share = 1.0;
        if (newton_pair || j < nlocal) {
          f[j][0] -= delx * fpair;
          f[j][1] -= dely * fpair;
          f[j][2] -= delz * fpair;
        }
        if (evflag) ev_tally(i, j, nlocal, newton_pair, v, 0.0, fpair, delx,
                             dely, delz);
      } else if (evflag) {
        ev_tally_full(i, v, 0.0, fpair, delx, dely, delz);
      }
      if (fdotr) {
        const double s = share * fpair;
        virial[0] += s * delx * delx;
        virial[1] += s * dely * dely;
        virial[2] += s * delz * delz;
        virial[3] += s * delx * dely;
        virial[4] += s * delx * delz;
        virial[5] += s * dely * delz;
      }
    }
  }
}

// allocate arrays
void PairTadah::allocate()
{
  int n = atom->ntypes+1;
  map = new int[n];
  memory->create(cutsq,n,n,"pair:cutsq");
  memory->create(setflag,n,n,"pair:setflag");
  for (int i = 1; i < n; i++)
    for (int j = i; j < n; j++) setflag[i][j] = 0;

  allocated = 1;
}

// REQUIRED processes the arguments to the pair_style command
void PairTadah::settings(int narg, char **arg)
{
  /* pair_style tadah: septic tables (C^3); pair_style tadah table cubic:
   * cubic tables (C^1), faster. LAMMPS calls this again on the same object
   * for a later pair_style tadah command, which keeps the pair_coeff: a
   * loaded potential then gets the tables of the new order. */
  tadah::TableOrder order = tadah::TableOrder::Septic;
  if (narg == 2 && strcmp(arg[0], "table") == 0 &&
      strcmp(arg[1], "cubic") == 0) {
    order = tadah::TableOrder::Cubic;
  } else if (narg != 0) {
    std::string args;
    for (int k = 0; k < narg; ++k) args += std::string(k ? " " : "") + arg[k];
    error->all(FLERR, "pair_style tadah {}: unknown arguments; pair_style "
               "tadah takes none, or table cubic", args);
  }
  const bool changed = order != table_order_;
  table_order_ = order;
  if (changed && lt && allocated) select_kernel();
}

/* Resolve the EAM-collapse fast path gate and build the phi, rho and F
 * tables of the order of table_order_. Called from select_kernel() after
 * lt->initialize(). Controlled by the EAMFAST config key (BOOL, default
 * true via the blueprint). When the model/descriptor combination does not
 * collapse (tadah::collapse_refusal, which the journal of a nested fit
 * asks too), or the builder refuses (e.g. a table misses the collapse
 * tolerance already in its top segment, so it has no certified range),
 * the reason is logged and the generic path kept.
 * On success the log states the order and node counts of the tables and
 * each table's certified range and tolerance. The tables cover every
 * element of the potential; the types' mapping only picks them
 * (eam_type_pairs, eam_element). */
void PairTadah::setup_eam_fastpath()
{
  lt->eam_fast = false;

  /* A DIMER potential (mpair_) has its own kernel, which its log line
   * names. */
  const std::string refusal = tadah::collapse_refusal(lt->c, lt->S);
  if (!refusal.empty()) {
    if (comm->me == 0)
      utils::logmesg(lmp, "  Tadah! collapse fast path unavailable: {}{}\n",
                     refusal, mpair_ ? "" : "; using the generic kernel");
    return;
  }

  /* The tables of this potential object, built by an earlier pair_coeff:
   * they do not depend on the mapping of the types, and are reused for the
   * same order (a driver's potential may serve pair styles of either). */
  const bool reuse = lt->eam_tables.valid &&
                     lt->eam_tables.has_mb == lt->initmb &&
                     lt->eam_tables.pairs.front().phi.order == table_order_;
  if (!reuse) {
    if (!lt->c.contains("WEIGHTS")) return;
    std::string why;
    if (!tadah::build_collapse(lt->c, lt->S, lt->eam_tables, why,
                               tadah::table_layout(table_order_))) {
      if (comm->me == 0)
        utils::logmesg(lmp, "  Tadah! collapse fast path unavailable: {}; "
                            "using the generic kernel\n", why);
      return;
    }
  }

  /* The element of each LAMMPS type (an index of eam_tables.Z, -1 for a
   * NULL type), the tables of each pair of types, and the one element of
   * every mapped type, if they share one. */
  const tadah::EamCollapseTables &T = lt->eam_tables;
  const int ntypes = atom->ntypes;
  std::vector<int> element(ntypes + 1, -1);
  lt->eam_element = -1;
  bool one = true;
  for (int t = 1; t <= ntypes; ++t) {
    const auto at = std::find(T.Z.begin(), T.Z.end(), lt->Z[t - 1]);
    if (lt->Z[t - 1] == 0 || at == T.Z.end()) continue;
    element[t] = static_cast<int>(at - T.Z.begin());
    if (lt->eam_element < 0) lt->eam_element = element[t];
    else if (element[t] != lt->eam_element) one = false;
  }
  if (!one) lt->eam_element = -1;
  lt->eam_type_pairs.assign(static_cast<std::size_t>(ntypes + 1) * (ntypes + 1),
                            tadah::EamPairRef{});
  for (int ti = 1; ti <= ntypes; ++ti)
    for (int tj = 1; tj <= ntypes; ++tj)
      if (element[ti] >= 0 && element[tj] >= 0)
        lt->eam_type_pairs[ti * (ntypes + 1) + tj] =
            tadah::pair_ref(T, element[ti], element[tj]);

  /* Scratch for the analytic pair term below the certified range (the fast
   * kernels are serial, one buffer per potential object). */
  lt->eam_scratch.resize(lt->S.descriptor_size());
  lt->eam_fast = true;
  if (comm->me == 0 && !reuse)
    utils::logmesg(lmp, "  Tadah! {}\n",
                   tadah::format_collapse_report(lt->eam_tables));
}

/* The radial tables of the two-body descriptor and of the radial functions
 * of the many-body descriptor, under RADTABLES true (a blueprint BOOL,
 * false by default): the generic kernels then evaluate the two-body
 * descriptor through lt->d2(), from tables of every pair of the potential's
 * elements (D2_Tabulated), and a many-body descriptor of radial functions
 * (DM_Base::radial_size() > 0) takes its radial functions from one table
 * (DM_Tabulated, its radial source). Each is built once per potential
 * object and kept for a later pair_coeff or pair_style. The EAM tables take
 * precedence; a DIMER potential has its own kernel; the log says why the
 * tables are not used, and which many-body descriptor stays analytic. A
 * table that does not certify refuses the potential (error->all). */
void PairTadah::setup_radial_tables()
{
  lt->d2_tab_on = false;
  tadah::models::DM_Base *dmb = lt->initmb ? lt->S.dmb : nullptr;
  if (dmb) dmb->set_radial_source(nullptr);
  if (!lt->c.contains("RADTABLES") || !lt->c.get<bool>("RADTABLES")) return;
  const bool d2 = lt->init2b && lt->S.d2b->size() > 0;
  const bool mb = dmb && dmb->size() > 0;
  std::string unused;
  if (lt->eam_fast)
    unused = "the EAM tables evaluate this potential";
  else if (mpair_)
    unused = "a DIMER potential has a kernel of its own";
  else if (!d2 && !mb)
    unused = "the potential has no two-body descriptor";
  if (!unused.empty()) {
    if (comm->me == 0)
      utils::logmesg(lmp, "  Tadah! radial tables unused: {}\n", unused);
    return;
  }
  const auto refuse = [&](const std::runtime_error &e) {
    error->all(FLERR, "pair_style tadah: RADTABLES true, but {}; with "
               "RADTABLES false the potential is evaluated analytically",
               e.what());
  };
  if (d2 && !lt->d2_tab) {
    std::vector<int> Z;
    for (std::size_t k = 0; k < lt->c.size("ATOM"); ++k)
      Z.push_back(tadah::core::PeriodicTable::find_by_symbol(
                      lt->c.get<std::string>("ATOM", k)).Z);
    try {
      lt->d2_tab = std::make_unique<tadah::D2_Tabulated>(*lt->S.d2b, Z);
    } catch (const std::runtime_error &e) {
      refuse(e);
    }
    if (comm->me == 0)
      utils::logmesg(lmp, "  Tadah! {}\n", lt->d2_tab->report());
  }
  lt->d2_tab_on = d2;
  if (!mb) return;
  if (dmb->radial_size() == 0) {
    if (comm->me == 0)
      utils::logmesg(lmp, "  Tadah! radial tables unused for {}: this "
                     "many-body descriptor is evaluated analytically\n",
                     dmb->label());
    return;
  }
  if (!lt->dm_tab) {
    try {
      lt->dm_tab = std::make_unique<tadah::DM_Tabulated>(*dmb);
    } catch (const std::runtime_error &e) {
      refuse(e);
    }
    if (comm->me == 0)
      utils::logmesg(lmp, "  Tadah! {}\n", lt->dm_tab->report());
  }
  dmb->set_radial_source(lt->dm_tab.get());
}

/* REQUIRED: set coefficients for one i,j type pair, called from pair_coeff.
 *
 * A pair_coeff that pair_style tadah refuses leaves it without a potential,
 * whatever refuses it: the argument checks below, Pair::map_element2type (a
 * number of elements other than the number of types, every type NULL), the
 * load of the file, initialize() (an element the potential does not have),
 * an EXTERN line with no driver's potential to adopt, or a later step. The
 * handler of this function-try-block releases the potential and rethrows
 * the error, so a library driver that catches it cannot run the potential
 * an earlier line gave (init_style() refuses a pair style without one). A
 * line LAMMPS refuses before it calls the pair style (`pair_coeff 1 1 ...`,
 * refused by Input::pair_coeff for a one_coeff style) does not reach it. */
void PairTadah::coeff(int narg, char **arg)
try {
  if (strcmp(arg[0],"*") != 0 || strcmp(arg[1],"*") != 0)
    error->all(FLERR,"Pair style tadah requires * * for pair_coeff");

  // Print Tadah version once on rank 0 (single source of truth: blueprint TOML).
  if (comm->me == 0) {
    const auto &bp = tadah::core::BlueprintParser::getBlueprintTadahRef();
    utils::logmesg(lmp, "  Tadah! version {}\n", bp.version);
  }

  if (narg < 3)
    error->all(FLERR,"Pair style tadah requires a potential file: pair_coeff * * <file> <elements...>");

  if (!allocated) allocate();

  // e.g. pair_coeff * * pot.tadah Ta Nb NULL
  map_element2type(narg - 3, arg + 3, true);

  if (strcmp(arg[2],"EXTERN") == 0) {
    /* Sentinel filename: adopt a driver-provided potential. Precedence:
     *  1. potential staged for this thread (whole-script input->file()
     *     drivers -- see stage_extern());
     *  2. a potential the driver gave this pair style through load()
     *     before this line executed (legacy per-line driver pattern), kept
     *     by every later EXTERN line until a pair_coeff loads a file or
     *     adopts a staged potential;
     *  3. hard error, also when the pair style holds a potential that is
     *     not the driver's: one an earlier `pair_coeff * * <file>` loaded,
     *     or one an earlier EXTERN adopted from the staged slot, which the
     *     driver has cleared since (both were adopted again without a
     *     word: a script ran with a potential it had not asked for). When
     *     the driver's load() of case 2 failed, its reason
     *     (last_load_error_) is in the message. */
    if (staged_extern_slot()) {
      lt = staged_extern_slot();
      lt_source_ = PotentialSource::Staged;
      lt_file_.clear();
    } else if (!(lt && lt_source_ == PotentialSource::DriverLoad)) {
      std::string why;
      if (lt && lt_source_ == PotentialSource::File)
        why = " (pair_style tadah holds the potential of '" + lt_file_ +
              "', loaded by an earlier pair_coeff; EXTERN adopts a potential "
              "the driver staged or gave this pair style with load())";
      else if (lt && lt_source_ == PotentialSource::Staged)
        why = " (pair_style tadah holds the potential an earlier pair_coeff "
              "* * EXTERN adopted from the staged slot, which the driver has "
              "cleared since; EXTERN adopts a potential the driver staged or "
              "gave this pair style with load())";
      else if (!last_load_error_.empty())
        why = " (last load() failed: " + last_load_error_ + ")";
      if (!lt) emit_load_notices("EXTERN (driver-provided)");  // of a failed load()
      error->all(FLERR,"pair_coeff * * EXTERN: no staged or pre-loaded Tadah potential{}",
                 why);
    }
  } else {
    /* A file: always read, replacing any potential the pair style holds
     * (an earlier file's, a driver's load() or an adopted staged one,
     * which its slot keeps alive for the driver), also after `pair_style
     * tadah` again, which keeps the pair style and its potential. */
    const bool loaded = PairTadah::load(narg, arg);
    emit_load_notices(arg[2]);
    if (!loaded && last_load_without_format_)
      error->all(FLERR, "pair_coeff: {}", last_load_error_);
    if (!loaded)   // load() left the pair style without a potential
      error->all(FLERR,"pair_coeff: failed to load Tadah potential from '{}': {}",
                 arg[2], last_load_error_);
    lt_source_ = PotentialSource::File;
    lt_file_ = arg[2];
  }
  // A potential a driver loaded (load(Context)) before pair_coeff * * EXTERN.
  emit_load_notices(strcmp(arg[2], "EXTERN") == 0
                        ? std::string("EXTERN (driver-provided)")
                        : std::string(arg[2]));

  /* Map the LAMMPS types to the potential's elements. A failure (an element
   * the potential does not have: "Symbol not in potential file: W") goes
   * through error->all like a load failure, so its reason reaches
   * log.lammps and the exception a library driver catches; thrown from
   * here it left LAMMPS without a log entry. */
  try {
    lt->initialize(narg, arg);
  } catch (const std::exception& e) {
    // A potential not mapped to the line's types is not run with (the
    // handler at the end of coeff() releases it).
    error->all(FLERR, "pair_coeff: failed to initialise Tadah potential '{}': {}",
               strcmp(arg[2], "EXTERN") == 0
                   ? std::string("EXTERN (driver-provided)")
                   : std::string(arg[2]),
               e.what());
  }

  // State the DM_REAM embedding reference and density form on every load: a
  // potential without an EMBF0 line is evaluated with the default ZERO
  // (F(0) = 0), which changes the energies of a tadah <= 1.5.0 potential -- a
  // LAMMPS WARNING says so (the tadah Logger notice is silent here: level
  // ERROR, std::cout only). A potential with a DM_REAM block alone: a DM_Embed
  // block has an embedding reference too (embf0_mode), but it is the block's
  // own REFERENCE line, not the EMBF0 key.
  if (comm->me == 0 && lt->initmb && lt->S.dmb &&
      tadah::models::context_has_ream(lt->c)) {
    if (const auto mode = lt->S.dmb->embf0_mode()) {
      if (lt->embf0_declared) {
        utils::logmesg(lmp, "  Tadah! DM_REAM embedding reference EMBF0 {}{}\n",
                       tadah::models::embf0_name(*mode),
                       *mode == tadah::models::EmbF0Mode::Zero
                           ? " (F(0) = 0 by construction)"
                           : " (raw embedding of tadah <= 1.5.0)");
      } else {
        utils::logmesg(lmp, "  Tadah! DM_REAM embedding reference EMBF0 {} "
                       "(key absent: default ZERO, F(0) = 0 by construction; "
                       "add EMBF0 FREE to reproduce tadah <= 1.5.0 energies)\n",
                       tadah::models::embf0_name(*mode));
        const std::string pot = strcmp(arg[2], "EXTERN") == 0
                                    ? std::string("EXTERN (driver-provided)")
                                    : std::string(arg[2]);
        error->warning(FLERR, "pair tadah: potential '{}' has no EMBF0 line; {}",
                       pot, tadah::models::embf0_absent_consequence(lt->linear));
      }
      // The density form: mandatory on a DM_REAM potential (the load above
      // refused one without it), so it is always stored here.
      if (const auto form = tadah::models::stored_rhoform(lt->c)) {
        using tadah::models::RhoForm;
        utils::logmesg(lmp, "  Tadah! DM_REAM density form RHOFORM {}{}\n",
                       tadah::models::rhoform_name(*form),
                       *form == RhoForm::Signed
                           ? " (signed amplitudes, the density before tadah 2.0.0)"
                       : *form == RhoForm::NonNeg
                           ? " (rho >= 0 by construction)"
                           : " (rho >= 0 and non-increasing by construction)");
      }
    }
  }

  if (comm->me == 0 && !lt->core.empty())
    utils::logmesg(lmp, "  Tadah! core: {}\n", lt->core.text());

  manybody_flag = lt->initmb || !lt->linear ? 1 : 0;
  single_enable = lt->linear && !lt->initmb ? 1 : 0;

  /* A potential of pairs of molecules (DIMER): its model, and the scratch of
   * one pair of molecules. */
  mpair_ = tadah::make_molecular_pair_model(*lt);
  mol_partners_found_ = false;
  if (lt->dimer && !mpair_)
    error->all(FLERR, "pair_coeff: no model of pairs of molecules evaluates "
               "the DIMER potential");
  if (mpair_) {
    if (comm->me == 0)
      utils::logmesg(lmp, "  Tadah! DIMER potential: {}\n",
                     mpair_->description());
    manybody_flag = 0;
    single_enable = 0;
    if (mpair_->kind().nsites() < 2 ||
        mpair_->kind().nsites() > kMaxMoleculeSites)
      error->all(FLERR, "pair_coeff: a molecule of {} atoms ({}); pair_style "
                 "tadah takes molecules of 2 to {} atoms",
                 mpair_->kind().nsites(), mpair_->kind().name(),
                 kMaxMoleculeSites);
    const std::size_t ns = mpair_->kind().nsites();
    mol_sites_.assign(2 * ns, 0);
    mol_type_.assign(2 * ns, 0);
    mol_x_.assign(6 * ns, 0.0);
    mol_e_.assign(2 * ns, 0.0);
    mol_f_.assign(3 * mpair_->site_pairs().size(), 0.0);
  }
  select_kernel();
} catch (...) {
  release_potential();
  throw;
}

void PairTadah::select_kernel()
{
  // The tables of the EAM fast path are of atoms, not of molecule pairs:
  // a DIMER potential (mpair_) is refused, and the log says so.
  setup_eam_fastpath();
  if (mpair_) lt->eam_fast = false;
  setup_radial_tables();

  /* compute_molecular_pairs sums the ghost atoms' forces, energies and
   * virials on their owners itself when newton is off: Comm::init reserves
   * reverse-communication buffers then only for comm_reverse_off. */
  comm_reverse_off = mpair_ ? 10 : 0;
  if (mpair_) {
    comm_reverse = 10;   // force, energy and virial of an atom (newton off)
    comm_forward = mpair_->kind().nsites() - 1;   // the molecule's atom IDs
  }
  else if (lt->eam_fast && lt->initmb) {
    comm_reverse = 1;   // scalar rho_bar
    comm_forward = 1;   // scalar F'
  }
  else if (!lt->initmb && lt->linear) {
    comm_reverse = 0;   // compute_2b / compute_2b_fast do no pair comm
    comm_forward = 0;
  }
  else if (lt->linear) {
    comm_reverse = lt->S.dmb->rhoi_size()+lt->S.d2b->size();
    comm_forward = lt->S.dmb->rhoip_size();
  }
  else {
    comm_reverse = lt->S.dmb->rhoi_size()+lt->S.d2b->size();
    comm_forward = lt->S.dmb->rhoip_size()+lt->S.d2b->size()+lt->S.dmb->size();
  }
}

void PairTadah::init_style()
// optional: style initialization: request neighbor list(s), error checks
{
  if (atom->tag_enable == 0)
    error->all(FLERR,"Pair style tadah requires atom IDs");
  /* LAMMPS runs once every type has a pair_coeff (setflag), which a
   * pair_coeff whose load or mapping failed has set; a driver that caught
   * that error (or whose load() failed) must not run: there is no potential. */
  if (!lt)
    error->all(FLERR,"pair_style tadah has no potential: the last pair_coeff, "
                     "or a driver's PairTadah::load(), failed (see its error)");

  no_virial_fdotr_compute = 0;
  if (lt->dimer && !mpair_)
    error->all(FLERR, "pair_style tadah: the DIMER potential was not "
               "set up by a pair_coeff command");
  if (!mpair_ && lt->capture_adjoint_state) require_capture_possible(lmp, *lt);
  if (mpair_) {
    neighbor->add_request(this, NeighConst::REQ_FULL);
    if (!atom->molecule_flag && atom->molecular != Atom::MOLECULAR)
      error->all(FLERR, "pair_style tadah with a DIMER potential requires "
                 "molecules: an atom style with bonds or molecule IDs, such "
                 "as atom_style bond");
    if (atom->map_style == Atom::MAP_NONE)
      error->all(FLERR, "pair_style tadah with a DIMER potential requires an "
                 "atom map (atom_modify map array or hash)");
    // The virial is tallied per pair of atoms (compute_molecular_pairs):
    // F dot r over the atoms would miss the pairs evaluated on other
    // processors.
    no_virial_fdotr_compute = 1;
    /* Every atom of a molecule within the neighbour cutoff of a local atom
     * must be on this processor: the ghost cutoff covers the neighbour
     * cutoff and the skin plus the largest molecule. */
    const double cut = mpair_->rcut_site() + neighbor->skin +
                       mpair_->kind().max_extent();
    if (comm->cutghostuser < cut) {
      comm->cutghostuser = cut;
      if (comm->me == 0)
        utils::logmesg(lmp, "  Tadah! ghost-atom cutoff set to {:.8} A: the "
                       "neighbour cutoff {:.8} A, the skin and the largest "
                       "molecule ({:.8} A), so that every molecule within "
                       "the cutoff is whole on each processor\n", cut,
                       mpair_->rcut_site(), mpair_->kind().max_extent());
    }
  } else if (lt->linear) {
    neighbor->add_request(this);
  } else {
    if (force->newton_pair == 0)
      error->all(FLERR,"Pair style tadah requires newton pair on for this potential.");
    // neighbor->add_request(this, NeighConst::REQ_FULL);
    neighbor->add_request(this, NeighConst::REQ_FULL | NeighConst::REQ_GHOST);
  }

  /* Under pair_style hybrid, Comm::init sizes the communication buffers by
   * the hybrid style's comm_forward, comm_reverse and comm_reverse_off,
   * which PairHybrid::settings() took from this style before a pair_coeff
   * loaded the potential and select_kernel() set them. The hybrid style
   * takes them here, before Comm::init. */
  if (auto *hybrid = dynamic_cast<PairHybrid *>(force->pair)) {
    hybrid->comm_forward = std::max(hybrid->comm_forward, comm_forward);
    hybrid->comm_reverse = std::max(hybrid->comm_reverse, comm_reverse);
    hybrid->comm_reverse_off = std::max(hybrid->comm_reverse_off, comm_reverse_off);
  }
}
double PairTadah::init_one(int i, int j) {
  // A potential of pairs of molecules: every atom of a molecule whose centre
  // is within the centre cutoff.
  if (mpair_) return mpair_->rcut_site();
  return lt->cutoff_max;
}
/* ---------------------------------------------------------------------- */
int PairTadah::pack_reverse_comm(int n, int first, double *buf)
{
  if (mpair_) {   // compute_molecular_pairs with newton off
    int m = 0;
    for (int k = first; k < first + n; ++k) {
      buf[m++] = atom->f[k][0];
      buf[m++] = atom->f[k][1];
      buf[m++] = atom->f[k][2];
      if (eflag_atom) buf[m++] = eatom[k];
      if (vflag_atom)
        for (int c = 0; c < 6; ++c) buf[m++] = vatom[k][c];
    }
    return m;
  }
  if (lt->eam_fast) {
    for (int k = 0; k < n; ++k) buf[k] = lt->eam_rho_bar[first+k];
    return n;
  }
  if (lt->linear)
    return lt->pack_reverse_linear(n,first,buf);
  else
    return lt->pack_reverse_nonlinear(n,first,buf);
}
/* ---------------------------------------------------------------------- */
void PairTadah::unpack_reverse_comm(int n, int *list, double *buf)
{
  if (mpair_) {
    int m = 0;
    for (int k = 0; k < n; ++k) {
      const int j = list[k];
      atom->f[j][0] += buf[m++];
      atom->f[j][1] += buf[m++];
      atom->f[j][2] += buf[m++];
      if (eflag_atom) eatom[j] += buf[m++];
      if (vflag_atom)
        for (int c = 0; c < 6; ++c) vatom[j][c] += buf[m++];
    }
    return;
  }
  if (lt->eam_fast) {
    for (int k = 0; k < n; ++k) lt->eam_rho_bar[list[k]] += buf[k];
    return;
  }
  if (lt->linear)
    lt->unpack_reverse_linear(n,list,buf);
  else
    lt->unpack_reverse_nonlinear(n,list,buf);
}
/* ---------------------------------------------------------------------- */
int PairTadah::pack_forward_comm(int n, int *list, double *buf,
                                 int /*pbc_flag*/, int * /*pbc*/)
{
  if (mpair_) {
    const int nm = mpair_->kind().nsites() - 1;
    int m = 0;
    for (int k = 0; k < n; ++k)
      for (int q = 0; q < nm; ++q)
        buf[m++] = ubuf(mol_partner_[static_cast<std::size_t>(list[k]) * nm + q]).d;
    return m;
  }
  if (lt->eam_fast) {
    for (int k = 0; k < n; ++k) buf[k] = lt->eam_fp[list[k]];
    return n;
  }
  if (lt->linear)
    return lt->pack_forward_linear(n,list,buf);
  else
    return lt->pack_forward_nonlinear(n,list,buf);
}
/* ---------------------------------------------------------------------- */
void PairTadah::unpack_forward_comm(int n, int first, double *buf)
{
  if (mpair_) {
    const int nm = mpair_->kind().nsites() - 1;
    int m = 0;
    for (int k = first; k < first + n; ++k)
      for (int q = 0; q < nm; ++q)
        mol_partner_[static_cast<std::size_t>(k) * nm + q] =
            static_cast<tagint>(ubuf(buf[m++]).i);
    return;
  }
  if (lt->eam_fast) {
    for (int k = 0; k < n; ++k) lt->eam_fp[first+k] = buf[k];
    return;
  }
  if (lt->linear)
    lt->unpack_forward_linear(n,first,buf);
  else
    lt->unpack_forward_nonlinear(n,first,buf);
}
/* Two atoms at one position: every descriptor divides by the distance, so the
 * forces would be nan. Not a physical structure; stop, naming the atom IDs. */
void PairTadah::refuse_coincident(int i, int j)
{
  const tagint a = std::min(atom->tag[i], atom->tag[j]);
  const tagint b = std::max(atom->tag[i], atom->tag[j]);
  error->one(FLERR,
             "pair_style tadah: atom IDs {} and {} are at the same position: "
             "two atoms at one position are not a physical structure (every "
             "force would be nan)", a, b);
}

double PairTadah::single(int i, int j, int itype, int jtype, double rsq,
                         double /*factor_coul*/, double /*factor_lj*/, double &fforce)
{
  if (rsq == 0.0) refuse_coincident(i, j);
  const tadah::models::D2_Base &d2b = lt->d2();
  tadah::core::aed_type aed(lt->S.descriptor_size());
  tadah::core::fd_type fd(lt->S.descriptor_size());
  aed.set_zero();
  // if (lt->bias)
  //   aed(0) = 1.0;
  int Zi = lt->Z[itype-1];
  int Zj = lt->Z[jtype-1];
  double rij = sqrt(rsq);
  d2b.calc_all(Zi,Zj,rij,rsq,aed, fd);
  fforce = lt->model->fpredict(fd,aed,0)/rij;
  double ei = lt->model->epredict(aed);
  // The fixed baseline of the pair (CORE lines).
  if (!lt->core_types.empty())
    if (const auto *t = lt->core_types[itype * (atom->ntypes + 1) + jtype]) {
      double v = 0.0, dv = 0.0;
      t->eval(rij, v, dv);
      ei += v;
      fforce -= dv / rij;
    }
  return ei;
}

using tadah::LammpsTadah;

void PairTadah::release_potential()
{
  mpair_.reset();   // it refers to lt
  lt.reset();
  lt_source_ = PotentialSource::None;
  lt_file_.clear();
}

void PairTadah::emit_load_notices(const std::string &pot)
{
  if (comm->me == 0)
    for (const std::string &n : load_notices_)
      error->warning(FLERR, "pair tadah: potential '{}': {}", pot, n);
  load_notices_.clear();
}

/* The text of pair_coeff for the potential file of @p e, which has no
 * format line: the command of the program tadah that writes the file with
 * it, and where that program comes from, as LAMMPS with this package
 * builds no tadah. */
static std::string without_format_line_text(
    const tadah::core::PotentialWithoutFormatLine &e)
{
  const std::string &file = e.file();
  const bool included = !e.included_at().empty();
  return file + (included ? " (" + e.included_at() + ")" : std::string()) +
         " has WEIGHTS and no POTENTIAL_FORMAT line. The program tadah "
         "writes the file with the line: " +
         tadah::core::upgrade_command(file) +
         (included ? ", and the CONFIG line then names the new file"
                   : ", and the new file is then given to pair_coeff") +
         ". tadah is not part of LAMMPS; it is built from the sources of "
         "this package (the Installation page of the Tadah! documentation).";
}

bool PairTadah::load(int argc, char **argv)
{
  last_load_error_.clear();
  last_load_without_format_ = false;
  load_notices_.clear();
  // The notices of the file's keys (parse and construction) go to
  // coeff(), which writes them as LAMMPS warnings, not to stderr.
  tadah::core::IgnoredKeyNoticeCapture notices;
  try
  {
    mpair_.reset();   // made for the potential it replaces; pair_coeff makes it
    lt.reset(new tadah::LammpsTadah(argc, argv));
    // A driver's; coeff() marks the potential of its file line as File.
    lt_source_ = PotentialSource::DriverLoad;
    lt_file_.clear();
    load_notices_ = notices.notices();
    return true;
  }
  catch (const tadah::core::PotentialWithoutFormatLine& e)
  {
    // A potential file without the format line: pair_coeff's own text.
    last_load_error_ = without_format_line_text(e);
    last_load_without_format_ = true;
    load_notices_ = notices.notices();
    release_potential();
    return false;
  }
  catch (const std::exception& e)
  {
    // Reported by coeff() through error->all: screen and log.lammps (rank
    // 0) and the exception every rank throws.
    last_load_error_ = e.what();
    load_notices_ = notices.notices();
    release_potential();                // ensure we own nothing
    return false;
  }
}

bool PairTadah::load(const tadah::core::Context& ctx)
{
    last_load_error_.clear();
    load_notices_.clear();
    tadah::core::IgnoredKeyNoticeCapture notices;  // see load(argc, argv)
    try {
        mpair_.reset();   // made for the potential it replaces; pair_coeff makes it
        lt.reset(new tadah::LammpsTadah(ctx));    // one copy inside ctor
        lt_source_ = PotentialSource::DriverLoad;
        lt_file_.clear();
        load_notices_ = notices.notices();
        return true;
    }
    catch (const std::exception& e) {
        // Reported by coeff() through error->all (pair_coeff * * EXTERN):
        // screen and log.lammps, and the exception a driver catches.
        last_load_error_ = e.what();
        load_notices_ = notices.notices();
        release_potential();
        return false;
    }
}

bool PairTadah::load(std::shared_ptr<tadah::LammpsTadah> shared_lt)
{
    /* Adopt a pre-built potential (driver-owned). Sub-object construction
     * already happened in the LammpsTadah ctor; coeff() still runs
     * initialize() + setup_eam_fastpath() on it (both idempotent), so all
     * per-pair_coeff state is refreshed exactly as in the ctx path. */
    mpair_.reset();   // made for the potential it replaces; pair_coeff makes it
    lt = std::move(shared_lt);
    lt_file_.clear();
    if (lt) {
      last_load_error_.clear();
      lt_source_ = PotentialSource::DriverLoad;
    } else {
      last_load_error_ = "no potential given (null shared LammpsTadah)";
      lt_source_ = PotentialSource::None;
    }
    return static_cast<bool>(lt);
}

bool PairTadah::load(tadah::core::Context&& ctx)
{
    last_load_error_.clear();
    load_notices_.clear();
    tadah::core::IgnoredKeyNoticeCapture notices;  // see load(argc, argv)
    try {
        mpair_.reset();   // made for the potential it replaces; pair_coeff makes it
        lt.reset(new tadah::LammpsTadah(std::move(ctx)));   // zero copies
        lt_source_ = PotentialSource::DriverLoad;
        lt_file_.clear();
        load_notices_ = notices.notices();
        return true;
    }
    catch (const std::exception& e) {
        load_notices_ = notices.notices();
        // Reported by coeff() through error->all (pair_coeff * * EXTERN):
        // screen and log.lammps, and the exception a driver catches.
        last_load_error_ = e.what();
        release_potential();
        return false;
    }
}
