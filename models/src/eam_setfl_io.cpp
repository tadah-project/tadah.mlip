// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/eam/eam_setfl_io.h>

#include <tadah/core/number_format.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <vector>

namespace tadah {
namespace models {

namespace {

/* "SETFL file 'Ta.eam.alloy'": the file @p path that the key @p key
 * names, as the messages of the reader name it. */
std::string named_file(const std::string &key, const std::string &path) {
  return key + " file '" + path + "'";
}

/* The bytes of the file @p path that @p key names; throws the reader's
 * message when it cannot be opened. */
std::string setfl_bytes(const std::string &path, const std::string &key) {
  std::ifstream in(path, std::ios::binary);
  if (!in.good())
    throw std::runtime_error(named_file(key, path) + " does not exist");
  std::ostringstream bytes;
  bytes << in.rdbuf();
  if (in.bad())
    throw std::runtime_error(named_file(key, path) + " cannot be read");
  return bytes.str();
}

}  // namespace

void EAMSetflIO::read_setfl(const std::string &path, const std::string &key) {
  read_setfl_text(setfl_bytes(path, key), path, key);
}

namespace {

// The smallest table a setfl file may have: the cubic spline that LAMMPS
// (PairEAM::interpolate) and tadah (gen_spline) fit through a table reads
// its third point.
constexpr int kMinSetflPoints = 3;
const char *const kSplineReason =
    " (the cubic spline that LAMMPS and tadah fit through a table reads its "
    "third point)";

// LAMMPS (pair_style eam/alloy, PairEAM::compute) and tadah (eval_value,
// D2_EAM, DM_EAM) evaluate a distance r below rcut at the spline index
// p = r / dr + 1, converted to int and clamped to the last interval of the
// table, whose points are r = 0, dr, ..., (nr - 1) dr: every r past the
// last point takes the table's last value. Setfl files put the cutoff at
// the last point, before it (the tables reach past rcut) or one step past
// it (rcut = nr x dr, the functions zero there); a cutoff further past the
// last point leaves the tables short of it. nr x dr may fall below rcut by
// this fraction of rcut: the rounding of decimals printed to 6 significant
// digits (C's %g rounds dr and rcut by up to 5e-6 each, relative) and more.
constexpr double kSetflCutoffTolerance = 1e-4;

/* The lines of a setfl text, read as LAMMPS pair eam/alloy reads them
 * (TextFileReader): lines 1-3 whole, every later line with its '#' comment
 * cut and split into words at whitespace ('\r' included), a line without
 * words skipped. Errors name the file and the line. */
class SetflLines {
public:
  SetflLines(const std::string &text, const std::string &path,
             const std::string &key)
      : text_(text), path_(path), key_(key) {}

  /* The next line, whole; false at the end of the text. */
  bool raw_line(std::string_view &out) {
    if (pos_ >= text_.size()) return false;
    const std::size_t nl = text_.find('\n', pos_);
    const std::size_t stop = nl == std::string::npos ? text_.size() : nl;
    out = std::string_view(text_).substr(pos_, stop - pos_);
    pos_ = nl == std::string::npos ? text_.size() : nl + 1;
    ++line_;
    return true;
  }

  /* The words of the next line that has any; false at the end. */
  bool next_words(std::vector<std::string_view> &words) {
    std::string_view l;
    while (raw_line(l)) {
      const std::size_t hash = l.find('#');
      if (hash != std::string_view::npos) l = l.substr(0, hash);
      words.clear();
      std::size_t i = 0;
      while (i < l.size()) {
        while (i < l.size() && is_blank(l[i])) ++i;
        const std::size_t b = i;
        while (i < l.size() && !is_blank(l[i])) ++i;
        if (i > b) words.push_back(l.substr(b, i - b));
      }
      if (!words.empty()) return true;
    }
    return false;
  }

  /* A header record of exactly n words, read as LAMMPS' next_values(m)
   * reads one: lines joined until they hold m words or more, the words
   * LAMMPS reads; the record ends with the line that completes them (LAMMPS
   * drops the rest of that line, and its next read starts on the next
   * line). The grid line: m = n = 5. The element record 'Z mass a lattice':
   * m = 2 (Z and the mass), so a and lattice must be on the mass's line;
   * `short_reason` says so when the record that ends there is short. */
  void record(std::size_t n, std::size_t m, const std::string &what,
              const std::string &fields,
              std::vector<std::string_view> &words,
              const std::string &short_reason = std::string()) {
    words.clear();
    std::vector<std::string_view> more;
    std::size_t first = 0;
    while (words.size() < m) {
      if (!next_words(more)) {
        if (words.empty())
          throw std::runtime_error(file() + ": the file ends before the " +
                                   what + " ('" + fields + "')");
        throw std::runtime_error(
            file() + ": the file ends inside the " + what + " ('" + fields +
            "'), which has " + std::to_string(words.size()) + " of its " +
            std::to_string(n) + " words");
      }
      if (words.empty()) first = line_;
      words.insert(words.end(), more.begin(), more.end());
    }
    if (words.size() == n) return;
    if (words.size() < n && !more_words_follow())
      throw std::runtime_error(
          file() + ": the file ends inside the " + what + " ('" + fields +
          "'), which has " + std::to_string(words.size()) + " of its " +
          std::to_string(n) + " words");
    throw std::runtime_error(
        at(first) + "the " + what + " is '" + fields + "', it has " +
        std::to_string(words.size()) + " words" +
        (line_ == first ? std::string()
                        : " on lines " + std::to_string(first) + "-" +
                              std::to_string(line_)) +
        (words.size() < n ? short_reason : std::string()));
  }

  /* Whether a line with words follows (the position is kept). */
  bool more_words_follow() {
    const std::size_t pos = pos_, line = line_;
    std::vector<std::string_view> rest;
    const bool more = next_words(rest);
    pos_ = pos;
    line_ = line;
    return more;
  }

  /* A table of n finite values, `name` (`count` = n), from the next line
   * with words on: it ends at the end of a line (LAMMPS' next_dvector reads
   * a table's last line and drops the words after its last value, so a
   * table that ends inside a line would be another potential in LAMMPS). */
  std::vector<double> table(int n, const std::string &name,
                            const std::string &count) {
    std::vector<double> values;
    // Each value takes two characters or more: an absurd n is not
    // allocated before the text runs out.
    values.reserve(std::min<std::size_t>(static_cast<std::size_t>(n),
                                         text_.size() / 2 + 1));
    std::vector<std::string_view> words;
    while (values.size() < static_cast<std::size_t>(n)) {
      if (!next_words(words))
        throw std::runtime_error(
            file() + ": the file ends inside the " + name + " table, after " +
            std::to_string(values.size()) + " of its " + count + " = " +
            std::to_string(n) + " values");
      for (std::size_t k = 0; k < words.size(); ++k) {
        if (values.size() == static_cast<std::size_t>(n))
          throw std::runtime_error(
              at(line_) + "the " + name + " table of " + count + " = " +
              std::to_string(n) + " values ends with word " +
              std::to_string(k) + " of this line, which has " +
              std::to_string(words.size()) +
              ": each table starts on a new line (LAMMPS drops the rest of "
              "a table's last line)");
        double v = 0.0;
        if (!core::parse_decimal_finite(words[k], v))
          throw std::runtime_error(
              at(line_) + "value " + std::to_string(values.size() + 1) +
              " of the " + name + " table, '" + std::string(words[k]) +
              "', is not a finite number");
        values.push_back(v);
      }
    }
    return values;
  }

  std::size_t line() const { return line_; }
  std::string file() const { return named_file(key_, path_); }
  std::string at(std::size_t line) const {
    return file() + ", line " + std::to_string(line) + ": ";
  }

private:
  static bool is_blank(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f';
  }

  const std::string &text_;
  const std::string &path_;
  const std::string &key_;
  std::size_t pos_ = 0;
  std::size_t line_ = 0;
};

/* The whole token as an int ([+-]digits in the range of int). */
bool parse_int_token(std::string_view tok, int &out) {
  if (!core::is_integer_literal(tok)) return false;
  if (!tok.empty() && tok.front() == '+') tok.remove_prefix(1);
  int v = 0;
  const auto r = std::from_chars(tok.data(), tok.data() + tok.size(), v);
  if (r.ec != std::errc() || r.ptr != tok.data() + tok.size()) return false;
  out = v;
  return true;
}

}  // namespace

void EAMSetflIO::read_setfl_text(const std::string &text,
                                 const std::string &path,
                                 const std::string &key) {
  // Parsed into a fresh table: a refused file leaves this one as it was.
  EAMSetflIO t;
  t.file_path_ = path;
  SetflLines in(text, path, key);
  std::vector<std::string_view> w;

  // Lines 1-3: comments, whatever they hold.
  std::string_view line3;
  for (int i = 0; i < 3; ++i)
    if (!in.raw_line(line3)) line3 = std::string_view();

  // The element line: <ntypes> <El1> [<El2> ...].
  if (!in.next_words(w))
    throw std::runtime_error(in.file() +
                             ": the file ends before the element line (the "
                             "number of element types and their names)");
  const std::size_t element_line = in.line();
  int ntypes = 0;
  if (!parse_int_token(w[0], ntypes) || ntypes <= 0) {
    // DYNAMO funcfl heuristic: its line 3 is "nrho drho nr dr rcut"
    // (int double int double double) where setfl has a comment.
    std::istringstream f3{std::string(line3)};
    int fn1 = 0, fn2 = 0; double fd1 = 0, fd2 = 0, fd3 = 0;
    if (f3 >> fn1 >> fd1 >> fn2 >> fd2 >> fd3)
      throw std::runtime_error(
          "'" + path + "' looks like a DYNAMO funcfl file "
          "(pair_style eam), which is not read: only setfl files "
          "(pair_style eam/alloy or eam/fs) are.");
    throw std::runtime_error(in.at(element_line) +
                             "the element line must start with the number "
                             "of element types, got '" +
                             std::string(w[0]) + "'");
  }
  if (ntypes != 1)
    throw std::runtime_error(
        "'" + path + "' declares " + std::to_string(ntypes) +
        " element types: only single-element setfl files (pair_style "
        "eam/alloy or eam/fs) are read.");
  if (w.size() != 2)
    throw std::runtime_error(
        in.at(element_line) +
        "the element line of a file of 1 element type is '1 <symbol>', it "
        "has " + std::to_string(w.size()) +
        (w.size() == 1 ? " word" : " words"));
  t.element_ = std::string(w[1]);

  // The grid: nrho drho nr dr rcut.
  in.record(5, 5, "grid line", "nrho drho nr dr rcut", w);
  const std::string grid_at = in.at(in.line());
  auto count = [&](std::string_view tok, const char *name) {
    int n = 0;
    if (!parse_int_token(tok, n) || n < kMinSetflPoints)
      throw std::runtime_error(grid_at + name +
                               " must be a whole number from 3 to "
                               "2147483647" + kSplineReason + ", got '" +
                               std::string(tok) + "'");
    return n;
  };
  auto positive = [&](std::string_view tok, const char *name) {
    double v = 0.0;
    if (!core::parse_decimal_finite(tok, v) || !(v > 0.0))
      throw std::runtime_error(grid_at + name +
                               " must be a positive finite number, got '" +
                               std::string(tok) + "'");
    return v;
  };
  t.nrho_ = count(w[0], "nrho");
  t.drho_ = positive(w[1], "drho");
  t.nr_   = count(w[2], "nr");
  t.dr_   = positive(w[3], "dr");
  t.rcut_ = positive(w[4], "rcut");

  // The r tables must reach the cutoff (kSetflCutoffTolerance), and the
  // spline index of a distance below rcut must be an int: what LAMMPS reads
  // otherwise is not the potential (the tables' last values up to rcut; an
  // undefined conversion).
  using core::format_roundtrip;
  const std::string fix =
      " Correct nr, dr or rcut on the grid line ('nrho drho nr dr rcut').";
  const double last = static_cast<double>(t.nr_ - 1) * t.dr_;
  const double reach = static_cast<double>(t.nr_) * t.dr_;
  if (!(reach >= t.rcut_ * (1.0 - kSetflCutoffTolerance)))
    throw std::runtime_error(
        grid_at + "the r tables do not reach the cutoff: nr = " +
        std::to_string(t.nr_) + " points dr = " + format_roundtrip(t.dr_) +
        " apart end at r = (nr - 1) x dr = " + format_roundtrip(last) +
        ", and rcut = " + format_roundtrip(t.rcut_) + " lies more than one "
        "step past their last point (nr x dr = " + format_roundtrip(reach) +
        "); LAMMPS (pair_style eam/alloy) and tadah would take each table's "
        "last value for every r from " + format_roundtrip(last) + " to " +
        format_roundtrip(t.rcut_) + "." + fix);
  const double index = t.rcut_ / t.dr_;
  if (!(index <= static_cast<double>(std::numeric_limits<int>::max())))
    throw std::runtime_error(
        grid_at + "rcut / dr = " + format_roundtrip(index) + " is above " +
        std::to_string(std::numeric_limits<int>::max()) + ": the spline index "
        "of a distance r below rcut, r / dr + 1, which LAMMPS (pair_style "
        "eam/alloy) and tadah compute as an int, would not fit one." + fix);

  // The element record: Z mass a lattice, read as LAMMPS' pair eam/alloy
  // reads it (next_values(2): Z and the mass, then the F(rho) table from
  // the next line), so a and lattice are on the line of the mass.
  in.record(4, 2, "element record", "Z mass a lattice", w,
            ": LAMMPS (pair eam/alloy) reads the record to the end of the "
            "line of its mass, and the F(rho) table from the next line");
  const std::string record_at = in.at(in.line());
  if (!parse_int_token(w[0], t.atomic_number_))
    throw std::runtime_error(record_at +
                             "the atomic number must be a whole number, "
                             "got '" + std::string(w[0]) + "'");
  auto finite = [&](std::string_view tok, const char *name) {
    double v = 0.0;
    if (!core::parse_decimal_finite(tok, v))
      throw std::runtime_error(record_at + name +
                               " must be a finite number, got '" +
                               std::string(tok) + "'");
    return v;
  };
  t.atomic_mass_   = finite(w[1], "the mass");
  t.lattice_param_ = finite(w[2], "the lattice constant");
  t.lattice_       = std::string(w[3]);

  // The setfl lattice label is an informational field with no fixed case
  // convention — real files use both "fcc" and "FCC". Keep the raw token for
  // messages, and normalise to lower case so the crystal routines
  // (eam_lattice::supported, the crystal of tadah expand) recognise it.
  t.lattice_raw_ = t.lattice_;
  for (auto &ch : t.lattice_)
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));

  // The tables; the lines after the z2r table are not read (nor are they
  // by LAMMPS).
  t.frho_ = in.table(t.nrho_, "F(rho)", "nrho");
  t.rhor_ = in.table(t.nr_, "rho(r)", "nr");
  t.z2r_  = in.table(t.nr_, "z2r(r)", "nr");

  t.rdr_   = 1.0 / t.dr_;
  t.rdrho_ = 1.0 / t.drho_;
  // LAMMPS convention: the embedding spline is valid up to (nrho-1)*drho.
  t.rhomax_ = (t.nrho_ - 1) * t.drho_;
  *this = std::move(t);
}

// Natural cubic spline, identical to the former D2_EAM/DM_EAM gen_splines.
void EAMSetflIO::gen_spline(int n, double delta,
                            const std::vector<double> &f,
                            std::vector<std::vector<double>> &spline) {
  // in lammps f is n+1, here is size n
  for (int m = 1; m <= n; m++) spline[m][6] = f[m - 1];

  spline[1][5]   = spline[2][6] - spline[1][6];
  spline[2][5]   = 0.5 * (spline[3][6] - spline[1][6]);
  spline[n - 1][5] = 0.5 * (spline[n][6] - spline[n - 2][6]);
  spline[n][5]   = spline[n][6] - spline[n - 1][6];

  for (int m = 3; m <= n - 2; m++)
    spline[m][5] = ((spline[m - 2][6] - spline[m + 2][6]) +
                    8.0 * (spline[m + 1][6] - spline[m - 1][6])) / 12.0;

  for (int m = 1; m <= n - 1; m++) {
    spline[m][4] = 3.0 * (spline[m + 1][6] - spline[m][6]) - 2.0 * spline[m][5] - spline[m + 1][5];
    spline[m][3] = spline[m][5] + spline[m + 1][5] - 2.0 * (spline[m + 1][6] - spline[m][6]);
  }

  spline[n][4] = 0.0;
  spline[n][3] = 0.0;

  for (int m = 1; m <= n; m++) {
    spline[m][2] = spline[m][5] / delta;
    spline[m][1] = 2.0 * spline[m][4] / delta;
    spline[m][0] = 3.0 * spline[m][3] / delta;
  }
}

void EAMSetflIO::build_splines() {
  frho_spline_.assign(nrho_ + 1, std::vector<double>(7, 0.0));
  rhor_spline_.assign(nr_ + 1, std::vector<double>(7, 0.0));
  z2r_spline_.assign(nr_ + 1, std::vector<double>(7, 0.0));
  gen_spline(nrho_, drho_, frho_, frho_spline_);
  gen_spline(nr_,   dr_,   rhor_, rhor_spline_);
  gen_spline(nr_,   dr_,   z2r_,  z2r_spline_);
}

double EAMSetflIO::eval_value(const std::vector<std::vector<double>> &spline,
                              double x, double rdx, int n) {
  double p = x * rdx + 1.0;
  int m = static_cast<int>(p);
  if (m < 1) m = 1;
  if (m > n - 1) m = n - 1;
  p -= m;
  if (p > 1.0) p = 1.0;
  const std::vector<double> &c = spline[m];
  return ((c[3] * p + c[4]) * p + c[5]) * p + c[6];
}

void EAMSetflIO::eval_spline(const std::vector<std::vector<double>> &spline,
                             double x, double rdx, int n, double &v,
                             double &d) {
  double p = x * rdx + 1.0;
  int m = static_cast<int>(p);
  if (m < 1) m = 1;
  if (m > n - 1) m = n - 1;
  p -= m;
  if (p > 1.0) p = 1.0;
  const std::vector<double> &c = spline[m];
  v = ((c[3] * p + c[4]) * p + c[5]) * p + c[6];
  d = (c[0] * p + c[1]) * p + c[2];
}

double EAMSetflIO::phi_tab(double r) const {
  return eval_value(z2r_spline_, r, rdr_, nr_) / r;
}

double EAMSetflIO::z2_tab(double r) const {
  return eval_value(z2r_spline_, r, rdr_, nr_);
}

double EAMSetflIO::rho_tab(double r) const {
  return eval_value(rhor_spline_, r, rdr_, nr_);
}

double EAMSetflIO::F_tab(double rho) const {
  double v, slope;
  eval_spline(frho_spline_, rho, rdrho_, nrho_, v, slope);
  // LAMMPS continues F linearly beyond the table's last density.
  if (rho > rhomax_) v += slope * (rho - rhomax_);
  return v;
}

namespace {

struct SharedSetfl {
  std::string bytes;                          // the contents it was parsed from
  std::shared_ptr<const EAMSetflIO> table;
};

std::mutex &shared_setfl_mutex() {
  static std::mutex m;
  return m;
}

std::map<std::string, SharedSetfl> &shared_setfl_tables() {
  static std::map<std::string, SharedSetfl> tables;
  return tables;
}

}  // namespace

std::shared_ptr<const EAMSetflIO> shared_setfl(const std::string &path,
                                               const std::string &key) {
  std::string bytes = setfl_bytes(path, key);
  // The path as given (path() of the table, and its messages) and the file
  // it names from this working directory: a relative path names another
  // file in another directory.
  std::error_code ec;
  const std::filesystem::path abs = std::filesystem::absolute(path, ec);
  if (ec)
    throw std::runtime_error(named_file(key, path) +
                             ": its path cannot be resolved: " +
                             ec.message());
  const std::string slot = abs.lexically_normal().string() + '\n' + path;

  std::lock_guard<std::mutex> lock(shared_setfl_mutex());
  SharedSetfl &entry = shared_setfl_tables()[slot];
  if (entry.table && entry.bytes == bytes) return entry.table;
  auto table = std::make_shared<EAMSetflIO>();
  table->read_setfl_text(bytes, path, key);
  table->build_splines();
  entry.bytes = std::move(bytes);
  entry.table = std::move(table);
  return entry.table;
}

} // namespace models
} // namespace tadah
