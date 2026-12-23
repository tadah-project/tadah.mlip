// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/*
 * column_titles -- the geometry of the value columns of stage2_loss.tadah,
 * stage2_outvar.tadah, stage2_params.tadah and stage2_stats.tadah, and the fitting of an indexed
 * title into it. Shared by NFP_Host, which writes the file headers, and the
 * journal, which names the columns (NFPLog::write_loss_section), so both
 * print the same title.
 */

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace tadah::solvers {

/* The narrowest value column: it holds L(ErRMSE)[avg] (14) and a space.
 * A run widens its columns to its longest metric title and a space
 * (NFP_Host::metric_column_width: L(SRMSE_GPA)[avg] has 17). */
inline constexpr std::size_t min_column_width = 15;

/* The width of a value column at DIGITS `digits`, the digits after the
 * decimal point of its scientific notation (sign, digit, point, the digits,
 * e+XX and a gap), never below min_column_width. */
inline std::size_t column_width(int digits)
{
    return static_cast<std::size_t>(
        std::max(digits + 9, static_cast<int>(min_column_width)));
}

/* The width of a value column of stage2_params.tadah and
 * stage2_best_params.tadah: `cw`, that of the value columns of the run,
 * widened to hold the longest of `labels`, the labels of the fitted values,
 * whole and a blank. A label cut to a narrower column loses what tells it
 * from another: the DATA block of a priority, elastic_bcc.WDBFILE[1] and
 * elastic_fcc.WDBFILE[1] in eleven characters. */
inline std::size_t params_column_width(std::size_t cw,
                                       const std::vector<std::string>& labels)
{
    for (const std::string& label : labels)
        cw = std::max(cw, label.size() + 1);
    return cw;
}

/* The longest title a column holds at DIGITS `digits`: L(VAR) always keeps
 * a gap of at least one space, and VAR is cut the same way. */
inline std::size_t column_title_budget(int digits)
{
    return column_width(digits) - 4;
}

namespace header_detail {
  /* Fit an indexed label "NAME[i]" into maxlen characters by shortening
   * NAME and keeping the index: "AMPGRIDMB[12]" -> "AMPGRID*[12]". Plain
   * truncation would cut every member of a family to the same "NAME[*",
   * leaving the collision resolver to number them ~2, ~3, ..., which is
   * unique but says nothing. Labels that fit, and labels without an index
   * (or whose index alone does not fit), are returned unchanged:
   * unique_label (nfp_host_impl.hpp) cuts those. */
  inline std::string fit_keep_index(std::string name, std::size_t maxlen)
  {
    if (name.size() <= maxlen) return name;
    const std::size_t br = name.rfind('[');
    if (br == std::string::npos || br == 0) return name;
    const std::string idx = name.substr(br);            /* "[12]" */
    if (idx.size() + 2 > maxlen) return name;
    return name.substr(0, maxlen - idx.size() - 1) + "*" + idx;
  }
}  // namespace header_detail

}  // namespace tadah::solvers
