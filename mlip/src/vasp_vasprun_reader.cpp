// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/dataset_readers/vasp_vasprun_reader.h>
#include <tadah/mlip/dataset_readers/missing_stress.h>

#include <tadah/core/periodic_table.h>
#include <tadah/core/utils.h>

#include <RapidXml/rapidxml.hpp>

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>
namespace tadah {
namespace mlip {

namespace {

/* The <v> rows of a varray node. */
std::vector<rx::xml_node<> *> rows_of(rx::xml_node<> *varray) {
  std::vector<rx::xml_node<> *> rows;
  for (auto v = varray->first_node("v"); v; v = v->next_sibling("v"))
    rows.push_back(v);
  return rows;
}

/* The three numbers of a <v> row (as the stream reads VASP's fixed-width
 * columns, which may touch: '1.0-2.0'); false when the row holds anything
 * else. */
bool three_numbers(const rx::xml_node<> *v, double &x, double &y, double &z) {
  std::istringstream ss(v->value());
  return static_cast<bool>(ss >> x >> y >> z) && (ss >> std::ws).eof();
}

/* The first child varray of `parent` named `name`, or null. */
rx::xml_node<> *varray_named(rx::xml_node<> *parent, const std::string &name) {
  for (auto n = parent->first_node("varray"); n; n = n->next_sibling("varray")) {
    auto a = n->first_attribute("name");
    if (a && std::string(a->value()) == name) return n;
  }
  return nullptr;
}

std::string trimmed(const rx::xml_node<> *v) {
  return tadah::core::trim(std::string(v->value()));
}

/* The first <i name="`name`"> element below `node`, at any depth, or null. */
rx::xml_node<> *i_named_below(rx::xml_node<> *node, const std::string &name) {
  for (auto c = node->first_node(); c; c = c->next_sibling()) {
    if (c->type() != rx::node_element) continue;
    if (std::string(c->name()) == "i") {
      auto a = c->first_attribute("name");
      if (a && std::string(a->value()) == name) return c;
    } else if (auto found = i_named_below(c, name)) {
      return found;
    }
  }
  return nullptr;
}

}  // namespace

VaspVasprunReader::VaspVasprunReader(StructureDB& stdb)
: DatasetReader(stdb),
  doc(std::make_unique<rx::xml_document<char>>()), stdb(stdb) {}

VaspVasprunReader::VaspVasprunReader(StructureDB& stdb, const std::string& filename)
: DatasetReader(stdb, filename),
  doc(std::make_unique<rx::xml_document<char>>()), stdb(stdb) {
  read_data(filename);
}

VaspVasprunReader::~VaspVasprunReader() = default;

std::string VaspVasprunReader::where() const {
  return "VASP vasprun.xml " + filename_ + ": ";
}

std::string VaspVasprunReader::where_calculation() const {
  return where() + "calculation " + std::to_string(calculation_) + ": ";
}

namespace {

/* Without data nodes: the parser keeps the text of an element in its value
 * alone, which is all the reader reads, and makes no node for each piece of
 * text (in a file of short elements, as much memory as the elements). */
constexpr int kParseFlags =
    rx::parse_validate_closing_tags | rx::parse_no_data_nodes;

/* What closes the text of a file cut after its last complete calculation,
 * and the null that ends the text for the parser. */
constexpr char kModelingEnd[] = "\n</modeling>\n";

/* True when a <calculation> element opens in `text` at or after `from`:
 * '<calculation' followed by '>', a blank or '/'. */
bool calculation_opens(std::string_view text, std::size_t from) {
  const std::string_view open = "<calculation";
  for (std::size_t p = text.find(open, from); p != std::string_view::npos;
       p = text.find(open, p + open.size())) {
    const std::size_t q = p + open.size();
    if (q == text.size() || text[q] == '>' || text[q] == '/' ||
        std::isspace(static_cast<unsigned char>(text[q])))
      return true;
  }
  return false;
}

/* Reads the first `size` bytes of `in` into `to`; false when it cannot. */
bool read_start(std::ifstream &in, char *to, std::size_t size) {
  in.clear();
  in.seekg(0);
  in.read(to, static_cast<std::streamsize>(size));
  return !in.bad() && static_cast<std::size_t>(in.gcount()) == size;
}

}  // namespace

void VaspVasprunReader::read_data(const std::string& filename) {
  filename_ = filename;
  std::ifstream infile(filename, std::ios::binary);
  if (!infile.good())
    throw std::runtime_error(where() + "cannot open the file");
  std::error_code size_error;
  const std::uintmax_t file_size =
      std::filesystem::file_size(filename, size_error);
  if (size_error)
    throw std::runtime_error(where() + "cannot read the file");

  doc->clear();
  ends_inside_ = 0;
  ends_after_ = 0;
  ends_before_first_ = false;
  // The text of the file, held once: the parser works in it in place, and a
  // file cut inside a calculation is closed in it, in the room reserved
  // after the text for kModelingEnd.
  std::vector<char>().swap(buffer_);
  buffer_.reserve(file_size + sizeof kModelingEnd);
  buffer_.resize(file_size + 1);
  infile.read(buffer_.data(), static_cast<std::streamsize>(file_size));
  if (infile.bad())
    throw std::runtime_error(where() + "cannot read the file");
  const std::size_t size = static_cast<std::size_t>(infile.gcount());
  buffer_.resize(size + 1);
  try {
    doc->parse<kParseFlags>(buffer_.data());
  } catch (const rx::parse_error &e) {
    // VASP writes the file as it runs: a run stopped, or still running,
    // leaves it without its end, and the parser stops at the end of the
    // text. Its complete calculations are read; the one it ends inside, if a
    // calculation opens after the last complete one, is skipped with a
    // warning (parse_data). An error before the end is a file that is not
    // well-formed.
    const char *at = e.where<char>();
    const bool at_end =
        at != nullptr && at >= buffer_.data() &&
        static_cast<std::size_t>(at - buffer_.data()) >= size;
    if (!at_end)
      throw std::runtime_error(where() + "not well-formed XML (" + e.what() + ")");
    // The parser ends the names and values it read with nulls in the
    // buffer: the text is read again, into the same buffer.
    doc->clear();
    if (!read_start(infile, buffer_.data(), size))
      throw std::runtime_error(where() + "cannot read the file");
    const std::string_view text(buffer_.data(), size);
    const std::string_view close = "</calculation>";
    const std::size_t last = text.rfind(close);
    std::size_t complete = 0;
    for (std::size_t p = text.find(close); p != std::string_view::npos;
         p = text.find(close, p + close.size()))
      ++complete;
    if (last == std::string_view::npos) {
      // No calculation is complete: nothing to read.
      const bool opens = calculation_opens(text, 0);
      std::vector<char>().swap(buffer_);
      if (!opens)
        ends_before_first_ = true;
      else
        ends_inside_ = 1;
    } else {
      // The text after the last complete calculation: the start of the
      // next one, or what VASP writes after the last (the final structure).
      const std::size_t cut = last + close.size();
      if (calculation_opens(text, cut))
        ends_inside_ = complete + 1;
      else
        ends_after_ = complete;
      // Within the reserved room: the buffer is not moved.
      buffer_.resize(cut + sizeof kModelingEnd);
      std::memcpy(buffer_.data() + cut, kModelingEnd, sizeof kModelingEnd);
      try {
        doc->parse<kParseFlags>(buffer_.data());
      } catch (const rx::parse_error &e2) {
        throw std::runtime_error(where() + "not well-formed XML (" +
                                 e2.what() + ")");
      }
    }
  }
}

void VaspVasprunReader::parse_data() {
  if (buffer_.empty()) {
    // The file ends before any calculation is complete.
    std::cerr << "WARNING: " << where() << "the file ends "
              << (ends_before_first_ ? "before its first calculation"
                                     : "inside calculation 1")
              << " (a run stopped while writing it)"
              << (ends_before_first_ ? "; " : ", which was skipped; ")
              << "0 structure(s) read." << std::endl;
    return;
  }
  rx::xml_node<> *root_node = doc->first_node("modeling");
  if (!root_node)
    throw std::runtime_error(where() + "no <modeling> root element");

  extract_atom_types(root_node);
  read_pstress(root_node);
  const std::size_t before = stdb.size();
  extract_calculations(root_node);
  if (ends_inside_ > 0)
    std::cerr << "WARNING: " << where() << "the file ends inside calculation "
              << ends_inside_ << " (a run stopped while writing it), which was "
              << "skipped; " << stdb.size() - before << " structure(s) read."
              << std::endl;
  else if (ends_after_ > 0)
    std::cerr << "WARNING: " << where() << "the file ends after calculation "
              << ends_after_ << ", without its closing </modeling> tag (a run "
              << "stopped, or still running); no calculation was skipped: "
              << stdb.size() - before << " structure(s) read." << std::endl;
}

int VaspVasprunReader::get_number_of_atoms() const {
  auto root_node = doc->first_node("modeling");
  if (!root_node)
    throw std::runtime_error(where() + "no <modeling> root element");

  auto atominfo_node = root_node->first_node("atominfo");
  if (!atominfo_node)
    throw std::runtime_error(where() + "no <atominfo> element");

  int count = 0;
  auto array_node = atominfo_node->first_node("array");
  if (array_node) {
    auto atoms_node = array_node->first_node("set");
    if (atoms_node) {
      for (auto rc_node = atoms_node->first_node("rc"); rc_node; rc_node = rc_node->next_sibling("rc")) {
        count++;
      }
    }
  }
  return count;
}

void VaspVasprunReader::extract_atom_types(rx::xml_node<> *root_node) {
  atom_types.clear();
  elements_.clear();
  auto atominfo_node = root_node->first_node("atominfo");
  if (atominfo_node) {
    auto array_node = atominfo_node->first_node("array");
    if (array_node) {
      auto atoms_node = array_node->first_node("set");
      if (atoms_node) {
        for (auto rc_node = atoms_node->first_node("rc"); rc_node; rc_node = rc_node->next_sibling("rc")) {
          auto c_node = rc_node->first_node("c");
          if (!c_node)
            throw std::runtime_error(where() + "atom " +
                                     std::to_string(atom_types.size() + 1) +
                                     " of <atominfo> has no element name");
          // VASP pads the name to two characters ('W ', 'O ').
          const std::string name = trimmed(c_node);
          try {
            elements_.push_back(tadah::core::PeriodicTable::find_by_symbol(name));
          } catch (const std::exception &) {
            throw std::runtime_error(where() + "atom " +
                                     std::to_string(atom_types.size() + 1) +
                                     " of <atominfo>, '" + name +
                                     "', is not an element symbol");
          }
          atom_types.push_back(name);
        }
      }
    }
  }
  if (atom_types.empty())
    throw std::runtime_error(where() + "no atoms in <atominfo>");
}

void VaspVasprunReader::read_pstress(rx::xml_node<> *root_node) {
  // <parameters> holds every parameter of the run (PSTRESS in its 'ionic'
  // separator), <incar> those its INCAR sets; a file with neither is read
  // with VASP's default, 0.
  pstress_ = 0.0;
  std::string element = "parameters";
  auto block = root_node->first_node(element.c_str());
  rx::xml_node<> *i = block ? i_named_below(block, "PSTRESS") : nullptr;
  if (!i) {
    element = "incar";
    block = root_node->first_node(element.c_str());
    i = block ? i_named_below(block, "PSTRESS") : nullptr;
  }
  if (!i) return;
  const std::string value = trimmed(i);
  std::istringstream iss(value);
  double p;
  std::string rest;
  if (!(iss >> p) || (iss >> rest))
    throw std::runtime_error(where() + "the PSTRESS of <" + element +
                             ">, '" + value + "', is not a number");
  pstress_ = p;
}

void VaspVasprunReader::extract_calculations(rx::xml_node<> *root_node) {
  size_t counter=0, without_stress=0, without_forces=0;
  for (auto calculation_node = root_node->first_node("calculation");
  calculation_node; calculation_node = calculation_node->next_sibling("calculation")) {

    calculation_ = counter + 1;
    extract_stress_tensor(calculation_node);
    if (!stress_tensor_bool) {
      // No stress tensor: zero stress and stress priority 0, so that a
      // STRESS fit ignores it.
      _s.stress.set_zero();
      _s.sweight = 0.0;
      ++without_stress;
    }
    stress_tensor_bool = false;

    // One geometry per calculation.
    size_t structures = 0;
    for (auto n = calculation_node->first_node("structure"); n;
         n = n->next_sibling("structure"))
      ++structures;
    if (structures != 1)
      throw std::runtime_error(where_calculation() + "has " +
                               std::to_string(structures) +
                               " <structure> elements, not 1");
    extract_basis_vectors_and_positions(calculation_node->first_node("structure"));
    // After the cell: with PSTRESS the energy needs its volume.
    extract_total_energy(calculation_node);

    extract_forces(calculation_node);
    if (!forces_found_) {
      // No forces: zero forces and force priority 0, so that a FORCE fit
      // ignores them.
      for (auto &a : _s.atoms) a.force = tadah::core::Vec3d(0.0, 0.0, 0.0);
      _s.fweight = 0.0;
      ++without_forces;
    }
    forces_found_ = false;

    // The file, as given, and the ionic step.
    _s.label = filename_ + " Structure " + std::to_string(++counter);
    stdb.add(_s);
    _s = Structure(); // reset
  }
  log_missing_stress("VASP vasprun.xml " + filename_, without_stress, counter);
  log_missing_forces("VASP vasprun.xml " + filename_, without_forces, counter);
}

void VaspVasprunReader::extract_total_energy(rx::xml_node<> *calculation_node) {
  // The free energy F, whose gradient the forces and the stress are.
  // PSTRESS 0: the calculation-level 'e_fr_energy'. (The calculation-level
  // 'e_wo_entrp' holds energy(sigma->0) in VASP 5.4.4, a labelling bug.)
  // PSTRESS set: VASP adds PV to the calculation-level energies (there
  // 'e_fr_energy' is the OUTCAR's 'enthalpy is  TOTEN'), and F is the
  // 'e_fr_energy' of the last <scstep>, the OUTCAR's 'free  energy   TOTEN',
  // where the two differ by PV alone. The <scstep> energies lack the terms
  // VASP adds after the electronic loop, a dispersion correction (IVDW)
  // among them, which the forces, the stress and TOTEN include: a
  // difference other than PV is refused, as is a missing PV.
  const auto value_of = [&](rx::xml_node<> *energy_node, const char *level) {
    bool found = false;
    if (energy_node) {
      for (auto energy_val_node = energy_node->first_node("i");
      energy_val_node; energy_val_node = energy_val_node->next_sibling("i")) {
        auto attribute = energy_val_node->first_attribute("name");
        if (attribute && std::string(attribute->value()) == "e_fr_energy") {
          const std::string value = energy_val_node->value();
          std::istringstream iss(value);
          double e;
          std::string rest;
          if (!(iss >> e) || (iss >> rest))
            throw std::runtime_error(
              where_calculation() + "the " + level +
              " <i name=\"e_fr_energy\"> value '" + value +
              "' is not a number");
          _s.energy = e;
          found = true;
        }
      }
    }
    return found;
  };

  if (!value_of(calculation_node->first_node("energy"), "calculation-level"))
    throw std::runtime_error(
      "VASP vasprun.xml " + filename_ + ": calculation " +
      std::to_string(calculation_) +
      " has no calculation-level <i name=\"e_fr_energy\"> (the free energy)");
  if (pstress_ == 0.0) return;

  const double calculation_level = _s.energy;
  std::ostringstream p;
  p << std::setprecision(15) << pstress_;
  rx::xml_node<> *last = nullptr;
  for (auto s = calculation_node->first_node("scstep"); s;
       s = s->next_sibling("scstep"))
    last = s;
  if (!last || !value_of(last->first_node("energy"), "last <scstep>'s"))
    throw std::runtime_error(
      where() + "calculation " + std::to_string(calculation_) +
      " has no <scstep> e_fr_energy, the free energy F of a run with "
      "PSTRESS = " + p.str() + " (the calculation-level e_fr_energy is "
      "F + PV); the OUTCAR of the run gives F");

  // PV with VASP's own conversion, 1 eV/A^3 = 1602.17733 kB (its
  // EVTOJ = 1.60217733e-19 J): it gives the difference within 1.4e-6 eV
  // (1.3e-9 of PV) on a 128-atom Ta relaxation at PSTRESS = 1000. The
  // tolerance, 1e-6 of PV and 1e-6 eV, also admits the CODATA 2018 value
  // (4.4e-7 of PV away) and the 8 decimals VASP prints. Per atom it is
  // 1e-5 eV at PSTRESS = 1000 and 16 A^3 per atom (2e-4 eV at 10000 and
  // 30 A^3), far below a dispersion energy (0.01-0.1 eV per atom).
  constexpr double kKbPerEvA3 = 1602.17733;
  const double pv = pstress_ * _s.get_volume() / kKbPerEvA3;
  const double difference = calculation_level - _s.energy;
  if (std::abs(difference - pv) > 1e-6 * std::abs(pv) + 1e-6) {
    std::ostringstream d, v;
    d << std::fixed << std::setprecision(8) << difference;
    v << std::fixed << std::setprecision(8) << pv;
    throw std::runtime_error(
      where_calculation() + "the calculation-level e_fr_energy minus the "
      "last <scstep>'s is " + d.str() + " eV, not PV = " + v.str() +
      " eV (PSTRESS = " + p.str() + " times the cell volume), so the file "
      "does not give the free energy F; the OUTCAR of the run gives F");
  }
}

void VaspVasprunReader::extract_stress_tensor(rx::xml_node<> *calculation_node) {
  rx::xml_node<> *varray = varray_named(calculation_node, "stress");
  if (!varray) return;
  const std::vector<rx::xml_node<> *> rows = rows_of(varray);
  if (rows.size() != 3)
    throw std::runtime_error(where_calculation() + "the stress varray has " +
                             std::to_string(rows.size()) + " rows, not 3");
  for (size_t r = 0; r < 3; ++r) {
    double x, y, z;
    if (!three_numbers(rows[r], x, y, z)) {
      // A value VASP could not print ('*****') is no stress tensor.
      std::cerr << "WARNING: " << where_calculation() << "the stress row "
                << r + 1 << ", '" << trimmed(rows[r])
                << "', cannot be read; the calculation is stored without "
                   "stress" << std::endl;
      _s.stress.set_zero();
      return;
    }
    _s.stress(r, 0) = x;
    _s.stress(r, 1) = y;
    _s.stress(r, 2) = z;
  }
  // VASP's tensor is pressure-signed (positive under compression);
  // Tadah stores the Cauchy stress, positive under tension.
  _s.stress *= -s_conv;
  stress_tensor_bool = true;
}

void VaspVasprunReader::extract_basis_vectors_and_positions(rx::xml_node<> *structure_node) {
  auto crystal_node = structure_node->first_node("crystal");
  rx::xml_node<> *basis = crystal_node ? varray_named(crystal_node, "basis") : nullptr;
  if (!basis)
    throw std::runtime_error(where_calculation() +
                             "the <structure> has no <crystal> basis varray");
  const std::vector<rx::xml_node<> *> vectors = rows_of(basis);
  if (vectors.size() != 3)
    throw std::runtime_error(where_calculation() + "the basis varray has " +
                             std::to_string(vectors.size()) + " rows, not 3");
  for (size_t r = 0; r < 3; ++r) {
    double x, y, z;
    if (!three_numbers(vectors[r], x, y, z))
      throw std::runtime_error(where_calculation() + "basis vector " +
                               std::to_string(r + 1) + ", '" +
                               trimmed(vectors[r]) +
                               "', is not three numbers");
    _s.cell(r, 0) = x;
    _s.cell(r, 1) = y;
    _s.cell(r, 2) = z;
  }

  rx::xml_node<> *positions = varray_named(structure_node, "positions");
  if (!positions)
    throw std::runtime_error(where_calculation() +
                             "the <structure> has no positions varray");
  const std::vector<rx::xml_node<> *> rows = rows_of(positions);
  if (rows.size() != atom_types.size())
    throw std::runtime_error(where_calculation() + "the positions varray has " +
                             std::to_string(rows.size()) + " rows for the " +
                             std::to_string(atom_types.size()) +
                             " atoms of <atominfo>");
  for (size_t index = 0; index < rows.size(); ++index) {
    double x, y, z;
    if (!three_numbers(rows[index], x, y, z))  // relative positions
      throw std::runtime_error(where_calculation() + "the position of atom " +
                               std::to_string(index + 1) + ", '" +
                               trimmed(rows[index]) +
                               "', is not three numbers");
    _s.add_atom(Atom(elements_[index], x, y, z, 0, 0, 0));
    // Rows-as-lattice-vectors: r = cell^T * frac.
    _s.atoms.back().position = _s.cell.transpose() * _s.atoms.back().position;
  }
}

void VaspVasprunReader::extract_forces(rx::xml_node<> *calculation_node) {
  forces_found_ = false;
  rx::xml_node<> *varray = varray_named(calculation_node, "forces");
  if (!varray) return;
  const std::vector<rx::xml_node<> *> rows = rows_of(varray);
  if (rows.size() != _s.atoms.size())
    throw std::runtime_error(where_calculation() + "the forces varray has " +
                             std::to_string(rows.size()) + " rows for the " +
                             std::to_string(_s.atoms.size()) +
                             " atoms of <atominfo>");
  for (size_t index = 0; index < rows.size(); ++index) {
    double x, y, z;
    if (!three_numbers(rows[index], x, y, z)) {
      // A value VASP could not print ('*****') is no forces.
      std::cerr << "WARNING: " << where_calculation() << "the force of atom "
                << index + 1 << ", '" << trimmed(rows[index])
                << "', cannot be read; the calculation is stored without "
                   "forces" << std::endl;
      return;
    }
    _s.atoms[index].force[0] = x;
    _s.atoms[index].force[1] = y;
    _s.atoms[index].force[2] = z;
  }
  forces_found_ = true;
}

void VaspVasprunReader::print_summary() const {
  std::cout << get_summary();
}

std::string VaspVasprunReader::get_summary() const {
  return stdb.summary();
}
} // namespace mlip
} // namespace tadah
