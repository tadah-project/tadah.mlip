// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/core/periodic_table.h>
#include <tadah/core/utils.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/dataset_readers/extxyz_reader.h>
#include <tadah/mlip/dataset_readers/missing_stress.h>
#include <tadah/mlip/structure.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace tadah {
namespace mlip {

namespace {

/* A stress and a virial of one frame agree when every entry of the stress
 * and of -virial/V differs by at most this, in eV/A^3 (1.6e-4 GPa): far
 * above the round-off of values written with eight decimals, far below a
 * stress that matters in a fit. */
constexpr double kStressVirialTolerance = 1e-6;

/* The prefixes of the names of reference values: none, then those of MACE
 * (REF_) and libatoms (DFT_, dft_) data. */
const char *const kPrefixes[] = {"", "REF_", "DFT_", "dft_"};

/* A problem in one frame: the line it is on and what it is. `incomplete`:
 * the file ends inside the frame. */
struct FrameError {
  size_t line;
  std::string what;
  bool incomplete = false;
};

std::vector<std::string> split_ws(const std::string &text) {
  std::istringstream iss(text);
  std::vector<std::string> out;
  std::string f;
  while (iss >> f) out.push_back(f);
  return out;
}

/* `text` as a number, all of it; throws FrameError otherwise. */
double frame_number(const std::string &text, size_t line,
                    const std::string &what) {
  char *end = nullptr;
  const double v = std::strtod(text.c_str(), &end);
  if (text.empty() || end == text.c_str() || *end != '\0' || !std::isfinite(v))
    throw FrameError{line, "'" + text + "' is not a number (" + what + ")"};
  return v;
}

/* `text` as a whole number >= 0, or -1. */
long whole_number(const std::string &text) {
  if (text.empty() || text.size() > 12) return -1;
  for (char c : text)
    if (!std::isdigit(static_cast<unsigned char>(c))) return -1;
  return std::stol(text);
}

std::string trim(const std::string &text) {
  const auto b = text.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) return "";
  const auto e = text.find_last_not_of(" \t\r\n");
  return text.substr(b, e - b + 1);
}

using KeyValues = std::vector<std::pair<std::string, std::string>>;

/* The key=value pairs of a comment line, in their order. A value is a bare
 * word, "..." (with \" and \\ inside) or {...}; a key without '=' is "T". */
KeyValues parse_comment(const std::string &text, size_t line) {
  KeyValues out;
  size_t i = 0;
  const size_t n = text.size();
  auto skip_ws = [&]() {
    while (i < n && std::isspace(static_cast<unsigned char>(text[i]))) ++i;
  };
  auto quoted = [&](const std::string &what) {
    // text[i] is the opening quote.
    std::string v;
    for (++i; i < n && text[i] != '"'; ++i) {
      if (text[i] == '\\' && i + 1 < n) ++i;
      v += text[i];
    }
    if (i >= n) throw FrameError{line, "an unclosed quote in " + what};
    ++i;
    return v;
  };
  for (skip_ws(); i < n; skip_ws()) {
    std::string key;
    if (text[i] == '"') {
      key = quoted("a key");
    } else {
      while (i < n && text[i] != '=' &&
             !std::isspace(static_cast<unsigned char>(text[i])))
        key += text[i++];
    }
    skip_ws();
    std::string value = "T";
    if (i < n && text[i] == '=') {
      ++i;
      skip_ws();
      if (i >= n) throw FrameError{line, "no value after '" + key + "='"};
      if (text[i] == '"') {
        value = quoted("the value of " + key);
      } else if (text[i] == '{') {
        const auto close = text.find('}', i);
        if (close == std::string::npos)
          throw FrameError{line, "an unclosed '{' in the value of " + key};
        value = text.substr(i + 1, close - i - 1);
        i = close + 1;
      } else {
        value.clear();
        while (i < n && !std::isspace(static_cast<unsigned char>(text[i])))
          value += text[i++];
      }
    }
    if (key.empty()) throw FrameError{line, "a value without a key"};
    for (const auto &kv : out)
      if (kv.first == key) throw FrameError{line, "the key " + key + " twice"};
    out.emplace_back(key, value);
  }
  return out;
}

/* One property of the atom lines: its name, type (S, R, I or L), number of
 * columns and first column. */
struct Column {
  std::string name;
  char type;
  size_t count;
  size_t first;
};

std::vector<Column> parse_properties(const std::string &value, size_t line) {
  std::vector<std::string> parts;
  std::string part;
  std::istringstream iss(value);
  while (std::getline(iss, part, ':')) parts.push_back(part);
  if (parts.empty() || parts.size() % 3 != 0)
    throw FrameError{line, "Properties=" + value +
                               " is not a list of name:type:count triples"};
  std::vector<Column> out;
  size_t first = 0;
  for (size_t k = 0; k < parts.size(); k += 3) {
    const std::string &type = parts[k + 1];
    const long count = whole_number(parts[k + 2]);
    if (parts[k].empty() || type.size() != 1 ||
        std::string("SRIL").find(type[0]) == std::string::npos || count < 1)
      throw FrameError{line, "Properties=" + value + ": '" + parts[k] + ":" +
                                 type + ":" + parts[k + 2] +
                                 "' is not a name, a type S, R, I or L and "
                                 "a count"};
    out.push_back({parts[k], type[0], static_cast<size_t>(count), first});
    first += static_cast<size_t>(count);
  }
  return out;
}

/* Nine values (row by row) or six in Voigt order xx yy zz yz xz xy. */
tadah::core::Matrix3d tensor(const std::string &key, const std::string &value,
                             size_t line) {
  const auto f = split_ws(value);
  if (f.size() != 9 && f.size() != 6)
    throw FrameError{line, key + " has " + std::to_string(f.size()) +
                               " values, not 9 or 6"};
  double v[9];
  for (size_t k = 0; k < f.size(); ++k) v[k] = frame_number(f[k], line, key);
  tadah::core::Matrix3d m;
  const size_t voigt[3][3] = {{0, 5, 4}, {5, 1, 3}, {4, 3, 2}};
  for (size_t i = 0; i < 3; ++i)
    for (size_t j = 0; j < 3; ++j)
      m(i, j) = f.size() == 9 ? v[3 * i + j] : v[voigt[i][j]];
  return m;
}

/* Whether a pbc value is periodic in all three directions. */
bool fully_periodic(const std::string &value, size_t line) {
  const auto f = split_ws(value);
  if (f.size() != 3)
    throw FrameError{line, "pbc=\"" + value + "\" does not have 3 values"};
  bool all = true;
  for (const auto &x : f) {
    std::string l;
    for (char c : x)
      l += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (l == "f" || l == "false")
      all = false;
    else if (l != "t" && l != "true")
      throw FrameError{line, "pbc=\"" + value + "\": '" + x +
                                 "' is not T or F"};
  }
  return all;
}

/* The structure of one frame: its comment line and its atom lines.
 * not_periodic: the frame's pbc is false in a direction. */
Structure parse_frame(const std::string &comment, size_t comment_line,
                      const std::vector<std::pair<size_t, std::string>> &atoms,
                      bool &not_periodic) {
  const KeyValues kv = parse_comment(comment, comment_line);
  auto find = [&](const std::string &key) -> const std::string * {
    for (const auto &p : kv)
      if (p.first == key) return &p.second;
    return nullptr;
  };

  const std::string *properties = find("Properties");
  const std::vector<Column> columns = parse_properties(
      properties ? *properties : "species:S:1:pos:R:3", comment_line);
  auto column = [&](const std::string &name) -> const Column * {
    for (const auto &c : columns)
      if (c.name == name) return &c;
    return nullptr;
  };

  // The names of the reference values come with one prefix per frame.
  std::string prefix;
  std::string prefix_name;  // the first name found with that prefix
  for (const char *pre : kPrefixes) {
    const std::string p(pre);
    std::string found;
    for (const char *key : {"free_energy", "energy", "stress", "virial"})
      if (find(p + key)) { found = p + key; break; }
    if (found.empty())
      for (const char *col : {"forces", "force"})
        if (column(p + col)) { found = p + col; break; }
    if (found.empty()) continue;
    if (!prefix_name.empty())
      throw FrameError{comment_line,
                       prefix_name + " and " + found +
                           " name two sets of values, and which one is the "
                           "reference cannot be told"};
    prefix = p;
    prefix_name = found;
  }

  const std::string *lattice = find("Lattice");
  if (!lattice)
    throw FrameError{comment_line,
                     "no Lattice, the cell that a Tadah! structure needs"};
  const std::string *pbc = find("pbc");
  not_periodic = pbc && !fully_periodic(*pbc, comment_line);

  const std::string *energy = find(prefix + "free_energy");
  if (!energy) energy = find(prefix + "energy");
  if (!energy)
    throw FrameError{comment_line,
                     "no energy (free_energy or energy, with the prefix REF_, "
                     "DFT_ or dft_ or none)"};

  Structure s;
  {
    const auto f = split_ws(*lattice);
    if (f.size() != 9)
      throw FrameError{comment_line, "Lattice has " + std::to_string(f.size()) +
                                         " values, not 9"};
    for (size_t i = 0; i < 3; ++i)
      for (size_t j = 0; j < 3; ++j)
        s.cell(i, j) = frame_number(f[3 * i + j], comment_line, "Lattice");
  }
  {
    const auto f = split_ws(*energy);
    if (f.size() != 1)
      throw FrameError{comment_line, "the energy is not one number"};
    s.energy = frame_number(f[0], comment_line, "energy");
  }

  const Column *species = column("species");
  const Column *pos = column("pos");
  const Column *forces = column(prefix + "forces");
  if (!forces) forces = column(prefix + "force");
  if (!species || species->type != 'S' || species->count != 1)
    throw FrameError{comment_line,
                     "Properties has no column species:S:1 (element symbols)"};
  if (!pos || pos->type != 'R' || pos->count != 3)
    throw FrameError{comment_line,
                     "Properties has no column pos:R:3 (positions)"};
  if (forces && (forces->type != 'R' || forces->count != 3))
    throw FrameError{comment_line, "the column " + forces->name +
                                       " is not of type R with 3 values"};
  const size_t width = columns.back().first + columns.back().count;

  for (const auto &a : atoms) {
    const auto f = split_ws(a.second);
    if (f.size() != width)
      throw FrameError{a.first, "expected " + std::to_string(width) +
                                    " columns (Properties), found " +
                                    std::to_string(f.size())};
    tadah::core::Element element;
    try {
      element = tadah::core::PeriodicTable::find_by_symbol(f[species->first]);
    } catch (const std::exception &ex) {
      throw FrameError{a.first, ex.what()};
    }
    double r[3], fr[3] = {0, 0, 0};
    for (size_t k = 0; k < 3; ++k)
      r[k] = frame_number(f[pos->first + k], a.first, "pos");
    if (forces)
      for (size_t k = 0; k < 3; ++k)
        fr[k] = frame_number(f[forces->first + k], a.first, forces->name);
    s.add_atom(Atom(element, r[0], r[1], r[2], fr[0], fr[1], fr[2]));
  }
  if (!forces) s.fweight = 0.0;

  const std::string *stress = find(prefix + "stress");
  const std::string *virial = find(prefix + "virial");
  tadah::core::Matrix3d from_virial;
  if (virial) {
    const double V = s.get_volume();
    if (!(V > 0))
      throw FrameError{comment_line,
                       "the Lattice has no volume, so the virial gives no "
                       "stress"};
    from_virial = tensor(prefix + "virial", *virial, comment_line);
    from_virial *= -1.0 / V;
  }
  if (stress) {
    s.stress = tensor(prefix + "stress", *stress, comment_line);
    if (virial) {
      double worst = 0;
      for (size_t i = 0; i < 3; ++i)
        for (size_t j = 0; j < 3; ++j)
          worst = std::max(worst, std::abs(s.stress(i, j) - from_virial(i, j)));
      if (worst > kStressVirialTolerance) {
        std::ostringstream os;
        os << prefix << "stress and -" << prefix << "virial/V differ by up to "
           << worst << " eV/A^3";
        throw FrameError{comment_line, os.str()};
      }
    }
  } else if (virial) {
    s.stress = from_virial;
  } else {
    s.stress.set_zero();
    s.sweight = 0.0;
  }
  return s;
}

} // namespace

ExtxyzReader::ExtxyzReader(StructureDB &db) : DatasetReader(db) {}

ExtxyzReader::ExtxyzReader(StructureDB &db, const std::string &filename)
    : DatasetReader(db, filename) {
  read_data(filename);
}

void ExtxyzReader::read_data(const std::string &filename) {
  filename_ = filename;
  file_.close();
  file_.clear();
  file_.open(filename);
  if (!file_.is_open())
    throw std::runtime_error("extended XYZ " + filename +
                             ": cannot open the file");
}

bool ExtxyzReader::is_extxyz(const std::string &first_line,
                             const std::string &second_line) {
  if (whole_number(trim(first_line)) < 1) return false;
  return second_line.find("Lattice=") != std::string::npos ||
         second_line.find("Properties=") != std::string::npos;
}

/* The file is read one frame at a time. */
void ExtxyzReader::parse_data() {
  file_.clear();
  file_.seekg(0);
  std::string text;
  size_t number = 0;  // of the line read last, 1-based
  size_t index = 0;   // of the frame, 1-based
  size_t stored = 0, without_forces = 0, without_stress = 0, not_periodic = 0;
  while (true) {
    bool more = false;
    while ((more = static_cast<bool>(std::getline(file_, text)))) {
      ++number;
      if (!tadah::core::is_blank_line(text)) break;
    }
    if (!more) break;
    ++index;
    const size_t first = number;
    try {
      const long natoms = whole_number(trim(text));
      if (natoms < 1)
        throw FrameError{number, "'" + trim(text) +
                                     "' is not a number of atoms (the first "
                                     "line of a frame)"};
      std::string comment;
      if (!std::getline(file_, comment))
        throw FrameError{number, "the file ends before the comment line", true};
      const size_t comment_line = ++number;
      std::vector<std::pair<size_t, std::string>> atoms;
      atoms.reserve(static_cast<size_t>(natoms));
      for (long a = 0; a < natoms; ++a) {
        if (!std::getline(file_, text))
          throw FrameError{number,
                           "the file ends after " + std::to_string(a) + " of " +
                               std::to_string(natoms) + " atom lines",
                           true};
        atoms.emplace_back(++number, std::move(text));
      }
      // A frame is incomplete when the file ends before its comment line,
      // before its last atom line, or inside that line (no newline after it):
      // a fault there is the cut. Any other fault refuses the file.
      const bool last_line_cut = file_.eof();
      bool np = false;
      Structure s;
      try {
        s = parse_frame(comment, comment_line, atoms, np);
      } catch (FrameError &e) {
        if (last_line_cut && e.line == number) e.incomplete = true;
        throw;
      }
      s.label = filename_ + " frame " + std::to_string(index);
      if (s.fweight == 0.0) ++without_forces;
      if (s.sweight == 0.0) ++without_stress;
      if (np) ++not_periodic;
      stdb.add(s);
      ++stored;
    } catch (const FrameError &e) {
      if (e.incomplete) {
        std::cerr << "WARNING: " << filename_ << ": the last frame (" << index
                  << ", from line " << first
                  << ") is incomplete and was skipped (line " << e.line << ": "
                  << e.what << "); " << stored << " structure(s) read"
                  << std::endl;
        break;
      }
      throw std::runtime_error(filename_ + ": frame " + std::to_string(index) +
                               ", line " + std::to_string(e.line) + ": " +
                               e.what + "; the file is refused");
    }
  }
  if (not_periodic > 0)
    std::cerr << "WARNING: " << filename_ << ": " << not_periodic << " of "
              << stored
              << " frames are not periodic in every direction (pbc); they are "
                 "read as periodic in all three, with the cell of their "
                 "Lattice"
              << std::endl;
  log_missing_forces("extended XYZ " + filename_, without_forces, stored);
  log_missing_stress("extended XYZ " + filename_, without_stress, stored);
}

void ExtxyzReader::print_summary() const { std::cout << get_summary(); }

std::string ExtxyzReader::get_summary() const { return stdb.summary(); }

} // namespace mlip
} // namespace tadah
