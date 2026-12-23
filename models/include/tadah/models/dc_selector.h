// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef DC_SELECTOR_H
#define DC_SELECTOR_H

#include <tadah/core/context.h>
#include <tadah/core/intercept_layout.h>
#include <tadah/models/descriptors/d_all.h>
#include <tadah/models/cut_all.h>
#include <tadah/models/descriptors/dm/embf0.h>
#include <tadah/models/inert_keys.h>
#include <tadah/models/functions/function_base.h>
#include <tadah/core/registry.h>

#include <utility>

namespace tadah {
  namespace models {

    class DC_Selector {
      public:
        int bias = 0;
        size_t dsize =0;  // size of the descriptor (bias + 2b + mb)
        size_t rsize =0;  // size of the density array (rhoi + rhoip)
        Cut_Base *c2b=nullptr;
        Cut_Base *cmb=nullptr;
        D2_Base *d2b=nullptr;
        DM_Base *dmb=nullptr;

        DC_Selector ()
        {};

        // It owns its cutoffs and descriptors: it is moved, not copied. The
        // one moved from is as a default-constructed one.
        DC_Selector(const DC_Selector&) = delete;
        DC_Selector& operator=(const DC_Selector&) = delete;
        DC_Selector(DC_Selector&& dc) noexcept { swap(dc); }
        DC_Selector& operator=(DC_Selector&& dc) noexcept
        {
          DC_Selector taken(std::move(dc));
          swap(taken);
          return *this;
        }

        explicit DC_Selector(const tadah::core::Context& c) {
          try {init(c);}catch(...){release();throw;}
        }
        explicit DC_Selector(tadah::core::Context& c) {
          try {init(c);}catch(...){release();throw;}
        }

        void init(tadah::core::Context &context) {
          resolve_embed_blocks(context);
          init(static_cast<const tadah::core::Context &>(context));
        }

        void init(const tadah::core::Context &input) {
          const bool component_blocks = !input.blocks("DESCRIPTOR").empty();
          tadah::core::Context resolved;
          if (component_blocks) { resolved=input; resolve_embed_blocks(resolved); }
          const auto &context=component_blocks?resolved:input;
          double rcutzero = 0.0; // for dummies

          // EMBF0 / RHOFORM without a DM_REAM block, and a WATOM weight
          // that no descriptor reads, have no effect: one stderr notice per
          // key and process, wherever a model is built.
          report_ream_only_keys(context);
          report_unread_watom(context);

          // The RCTYPE, RCUT and list values of a single descriptor's line,
          // as D2_mJoin and DM_mJoin check theirs: refused in a
          // configuration, reported in a potential when no descriptor reads
          // them.
          D_mJoin::check_single_lines(context);

          // MPARAMS values the model's function does not read: refused in
          // a configuration, reported in a potential.
          check_mparams_count(context);

          bias = static_cast<int>(tadah::core::n_intercept_columns(context));

          if (context.get<bool>("INIT2B")) {
            double rcut2b = context.get<double>("RCUT2BMAX");
            require_spatial_cutoffs(context, "RCTYPE2B");
            c2b = tadah::core::factory<Cut_Base,double&>( context.get<std::string>("RCTYPE2B"), rcut2b );
            d2b = tadah::core::factory<D2_Base,const tadah::core::Context&>( context.get<std::string>("TYPE2B"), context );
            d2b->warn_if_discontinuous_noncompact();
            // A form below C^3: a warning once per process (cutoffs.h).
            warn_below_c3(*d2b);
          }
          else {
            c2b = tadah::core::factory<Cut_Base,double&>( "Cut_Dummy", rcutzero );
            d2b = tadah::core::factory<D2_Base,const tadah::core::Context&>( "D2_Dummy", context );
          }

          if (context.get<bool>("INITMB")) {
            double rcutmb = context.get<double>("RCUTMBMAX");
            if (component_blocks) {
              auto children=embed_contexts(context);
              for (const auto &child : children)
                require_spatial_cutoffs(child, "RCTYPEMB");
              cmb = new Cut_Dummy(rcutmb);
              if(children.size()==1)
                dmb=tadah::core::factory<DM_Base,const tadah::core::Context&>(children[0].get<std::string>("TYPEMB"),children[0]);
              else dmb=new DM_mJoin(context);
            } else {
              require_spatial_cutoffs(context, "RCTYPEMB");
              cmb = tadah::core::factory<Cut_Base,double&>( context.get<std::string>("RCTYPEMB"), rcutmb );
              dmb = tadah::core::factory<DM_Base,const tadah::core::Context&>( context.get<std::string>("TYPEMB"), context );
            }
            dmb->warn_if_discontinuous_noncompact();
            warn_below_c3(*dmb);
          }
          else {
            cmb = tadah::core::factory<Cut_Base,double&>( "Cut_Dummy", rcutzero );
            dmb = tadah::core::factory<DM_Base,const tadah::core::Context&>( "DM_Dummy", context );
          }

          // The blocks' first indices, the size of the descriptor and
          // density arrays
          place();
        }

        size_t descriptor_size() const { return dsize; }
        size_t density_size() const { return rsize; }

        ~DC_Selector()
        {
          release();
        }

      private:
        void swap(DC_Selector& dc) noexcept {
          std::swap(bias,dc.bias);
          std::swap(dsize,dc.dsize);
          std::swap(rsize,dc.rsize);
          std::swap(c2b,dc.c2b);
          std::swap(cmb,dc.cmb);
          std::swap(d2b,dc.d2b);
          std::swap(dmb,dc.dmb);
        }

        void release() {
          if (d2b)
            delete d2b;
          if (c2b)
            delete c2b;
          if (cmb)
            delete cmb;
          if (dmb)
            delete dmb;
          d2b=nullptr;c2b=nullptr;cmb=nullptr;dmb=nullptr;
        }

      private:
        /* The layout of init(), for `bias` intercept
         * columns: the two-body block from column bias, the many-body
         * block after it, the density array with rho_i from 0 and
         * F'(rho_i) right after it (where each descriptor's constructor
         * puts them, and where pair_style tadah exchanges them); dsize and
         * rsize of those sizes. */
        void place() {
          d2b->set_fidx(static_cast<size_t>(bias));
          dmb->set_fidx(static_cast<size_t>(bias) + d2b->size());
          dmb->set_rfidx(0);
          dmb->set_drfidx(dmb->rhoi_size());
          dsize = static_cast<size_t>(bias) + d2b->size() + dmb->size();
          rsize = dmb->rhoi_size() + dmb->rhoip_size();
        }

    };
  } // namespace models
} // namespace tadah
#endif
