// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/*
 * PotHeaderWriter -- writes commented (#) metadata headers into potential files.
 *
 * Two levels of detail:
 *   * write_best_header()    -- full, self-contained header for best_pot.tadah
 *                              (enough information to reproduce the HPO run)
 *   * write_archive_header() -- compact header for periodic pot/best_pot archives
 *
 * All output lines are prefixed with '#' so TADAH parsers skip them.
 * Target line width <= 80 characters where practical.
 */

#include <tadah/core/context.h>
#include <tadah/mlip/load_transforms.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/training_record.h>
#include <cstddef>
#include <ostream>
#include <set>
#include <string>
#include <vector>

namespace tadah::solvers {

// Forward declarations
class  NFPTargets;
struct OptimizerSpec;
template<class P> struct EvalResult;

class PotHeaderWriter
{
public:
    /* ------------------------------------------------------------------ *
     *  Full header for best_pot.tadah -- self-contained run summary;
     *  train_elements: NFP_Host::train_elements(), the line "Elements"
     * ------------------------------------------------------------------ */
    template<class ParamVec>
    static void write_best_header(
        std::ostream&                       os,
        const EvalResult<ParamVec>&         result,
        const NFPTargets&                   trg,
        const core::Context&                master_ctx,
        const core::Context&                val_ctx,
        const mlip::StructureDB&            train_stdb,
        const mlip::StructureDB&            val_stdb,
        const std::set<core::Element>&      train_elements,
        const std::vector<std::string>&     param_labels,
        const mlip::LoadTransformReport&    report,
        std::size_t                         cw,
        int                                 prec);

    /* ------------------------------------------------------------------ *
     *  Compact header for periodic pot archives (pot_N.tadah)
     * ------------------------------------------------------------------ */
    template<class ParamVec>
    static void write_archive_header(
        std::ostream&                os,
        const EvalResult<ParamVec>&  result,
        std::size_t                  cw,
        int                         prec);

    /* ------------------------------------------------------------------ *
     *  Compact header for best pot archives (best_pot_N.tadah)
     * ------------------------------------------------------------------ */
    template<class ParamVec>
    static void write_best_archive_header(
        std::ostream&                os,
        const EvalResult<ParamVec>&  result,
        const NFPTargets&            trg,
        std::size_t                  cw,
        int                         prec);

    /* ------------------------------------------------------------------ *
     *  The potential file: the format line, a header above, the potential
     * ------------------------------------------------------------------ */
    /** Writes the potential file of @p pot, the context of an evaluation,
     * with the header @p header (the text of one of the functions above;
     * empty: none): the format line, the header, the training record
     * @p record of the evaluation (NFPTargets::record_of: the run's, with
     * the evaluation's values of a searched key), the comment block right
     * above the key lines, then pot.write_potential(os, sig_digits) of a
     * copy with the keys of the architecture alone
     * (mlip::keep_architecture_keys: the resolved ESHIFT and LSCALE among
     * them; no DBFILE, no key that prepared the training data, no run
     * setting, no setting of the fit): mlip::write_potential_with_record.
     * The context itself keeps them, so the PC_LAMMPS potential built from
     * it is built at the run's VERBOSE. best_pot.tadah (its rank-local
     * mirrors have its bytes), the durable best and the BDUMP and DUMP
     * archives are written through it. */
    static void write_potential(std::ostream&                 os,
                                const std::string&            header,
                                const core::Context&          pot,
                                const mlip::TrainingRecord&   record,
                                int                           sig_digits);

private:
    static constexpr int W  = 78;   // target line width (inside "# ")
    static constexpr int KW = 24;   // key column width

    /* ---- tiny formatting helpers ------------------------------------ */
    static void rule   (std::ostream& os);                    // # ====...
    static void thin   (std::ostream& os);                    // # ----...
    static void blank  (std::ostream& os);                    // #
    static void heading(std::ostream& os, const std::string& title);
    static void kv     (std::ostream& os,
                        const std::string& key,
                        const std::string& val);
    static void line   (std::ostream& os, const std::string& text);
    static void wrap   (std::ostream& os,
                        const std::string& prefix,
                        const std::vector<std::string>& items,
                        int max_width = W);

    static std::string fmt_double(double v, int prec = 4);
    static std::string fmt_timestamp();
    static std::string file_timestamp(const std::string& path);

    /* ---- section writers -------------------------------------------- */
    static void write_banner       (std::ostream& os, std::size_t best_iter,
                                    std::size_t eval_iter, double loss);
    static void write_data_section (std::ostream& os,
                                    const mlip::StructureDB& train,
                                    const mlip::StructureDB& val,
                                    const std::set<core::Element>& train_elements,
                                    const core::Context& train_ctx,
                                    const core::Context& val_ctx);
    static void write_load_transforms_section(std::ostream& os,
                                              const mlip::LoadTransformReport& report);
    static void write_optim_section(std::ostream& os,
                                    const NFPTargets& trg,
                                    const std::vector<std::string>& labels);
    static void write_loss_section (std::ostream& os,
                                    const NFPTargets& trg);
    template<class ParamVec>
    static void write_result_table (std::ostream& os,
                                    const EvalResult<ParamVec>& e,
                                    const NFPTargets& trg,
                                    std::size_t cw, int prec);
};

}   // namespace tadah::solvers
