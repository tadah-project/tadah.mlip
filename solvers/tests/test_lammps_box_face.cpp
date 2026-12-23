// SPDX-License-Identifier: LGPL-2.1-or-later
// test_lammps_box_face.cpp
//
// A 4-atom hcp Ta cell whose atom 1 lies on the three lower faces of the
// box, as `fix box/relax` leaves an atom created at the lattice origin: the
// periodic image of atom 1, x + (xhi - xlo), rounds to just below the upper
// face. The LAMMPS library the tests link, built with the pair style and so
// with the patch lammps/integration/patches/periodic-images.patch of its
// src/atom_vec.cpp, must give the half neighbour list of newton on every
// pair of the cell: `run 0` on the cell as
// read and on the cell with atom 1 moved by 1e-15 A along x gives the same
// energy per atom, pressure and number of neighbours. The cell runs with
// LAMMPS's own lj/cut and with pair_style tadah and the linear Ta
// potential shipped with the tests (data/bench_ta.tadah), with the binned
// neighbour lists `bin` and `multi`.

#include "catch2/catch.hpp"

#include <tadah/core/periodic_table.h>
#include <tadah/solvers/runners.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <atom.h>
#include <domain.h>
#include <force.h>
#include <input.h>
#include <library.h>
#include <neigh_list.h>
#include <pair.h>
#include <pair_tadah.h>

#include <cmath>
#include <exception>
#include <string>
#include <vector>

#ifndef TADAH_BENCH_DEFAULT_POT
#error "TADAH_BENCH_DEFAULT_POT (solvers/tests/CMakeLists.txt) names the shipped potential"
#endif

namespace {

using LMPPtr = LammpsRunner::LMPPtr;

/* The cell: the box and the atoms as a LAMMPS data file gives them, digit
 * for digit (the region and create_atoms read them as read_data does). */
const std::vector<std::string> kCell = {
    "units metal",
    "atom_style atomic",
    "atom_modify map array",
    "boundary p p p",
    "newton on",
    "region box block -0.007490509007426871 2.965169112936288"
    " -0.012973942175415662 5.135823556639588"
    " -0.012231949987944746 4.842100885169956 units box",
    "create_box 1 box",
    "create_atoms 1 single -0.007490509007426871 -0.012973942175415632"
    " -0.012231949987944735 units box",
    "create_atoms 1 single 1.4788393019644301 2.5614248072320858"
    " -0.012231949987944725 units box",
    "create_atoms 1 single 1.4788393019644301 4.277690640170421"
    " 2.414934467591006 units box",
    "create_atoms 1 single -0.00749050900742687 1.703291890762919"
    " 2.414934467591006 units box",
    "mass 1 180.94788",
};

struct Result {
    double pe_atom;
    double press;
    long neighbours;
};

/* Runs @p lines in a new instance; "" when every line ran, else the
 * failing line and its message. */
std::string execute(const LMPPtr& lmp, const std::vector<std::string>& lines) {
    for (const std::string& line : lines) {
        try {
            lmp->input->one(line);
        } catch (const std::exception& e) {
            return "'" + line + "': " + e.what();
        }
    }
    return "";
}

/* `run 0` and what it gave: the energy per atom, the pressure and the
 * number of neighbours in the list of the pair style. */
Result run0(const LMPPtr& lmp) {
    const std::string err = execute(lmp, {"run 0 post no"});
    INFO("run 0: " << err);
    REQUIRE(err.empty());
    const LAMMPS_NS::NeighList* list = lmp->force->pair->list;
    REQUIRE(list != nullptr);
    long n = 0;
    for (int ii = 0; ii < list->inum; ++ii) n += list->numneigh[list->ilist[ii]];
    return {lammps_get_thermo(lmp.get(), "pe") / lammps_get_thermo(lmp.get(), "atoms"),
            lammps_get_thermo(lmp.get(), "press"), n};
}

}  // namespace

/* Pins: in each of the four runs (lj/cut and pair_style tadah, neighbour
 * lists bin and multi) atom 1 lies exactly on the lower x face, its periodic
 * image xlo + (xhi - xlo) lies below xhi (the cell still shows the case),
 * the pair style of tadah is linear (a half list), and the cell as read and
 * the cell with atom 1 moved by 1e-15 A give the same number of neighbours,
 * the same energy per atom to 1e-9 eV and the same pressure to 1e-6 bar.
 * Before the fix: fails in all four, with the same numbers for bin and
 * multi: as read against moved, lj/cut 181 against 184 neighbours,
 * -0.7138279 against -0.7465318 eV per atom and -22196 against -23419 bar;
 * pair_style tadah 169 against 172, -7.8604307 against -7.9476612 eV per
 * atom and 64713 against 76991 bar. */
TEST_CASE("LAMMPS: an atom on the lower faces of the box loses no pair of "
          "the half neighbour list (lj/cut and a linear pair_style tadah, "
          "neighbour lists bin and multi)",
          "[lammps_box_face]") {
    tadah::core::PeriodicTable::initialize();
    struct Style {
        const char* name;
        std::vector<std::string> lines;
    };
    const std::vector<Style> styles = {
        {"lj/cut", {"pair_style lj/cut 5.6", "pair_coeff * * 0.1 2.65"}},
        {"tadah", {"pair_style tadah",
                   std::string("pair_coeff * * ") + TADAH_BENCH_DEFAULT_POT + " Ta"}},
    };
    for (const Style& style : styles) {
        for (const char* nbin : {"bin", "multi"}) {
            DYNAMIC_SECTION(style.name << ", neighbor 2.0 " << nbin) {
                auto lmp = LammpsRunner().create_instance(
                    {"lmp", "-log", "none", "-screen", "none"});
                REQUIRE(lmp != nullptr);
                std::vector<std::string> lines = kCell;
                lines.insert(lines.end(), style.lines.begin(), style.lines.end());
                lines.push_back(std::string("neighbor 2.0 ") + nbin);
                const std::string setup = execute(lmp, lines);
                INFO("setup: " << setup);
                REQUIRE(setup.empty());

                const LAMMPS_NS::Domain* domain = lmp->domain;
                const int one = lmp->atom->map(1);
                REQUIRE(one >= 0);
                REQUIRE(lmp->atom->x[one][0] == domain->boxlo[0]);
                REQUIRE(domain->boxlo[0] + domain->xprd < domain->boxhi[0]);
                if (std::string(style.name) == "tadah") {
                    auto* pt = dynamic_cast<LAMMPS_NS::PairTadah*>(lmp->force->pair);
                    REQUIRE(pt != nullptr);
                    REQUIRE(pt->lammps_tadah() != nullptr);
                    REQUIRE(pt->lammps_tadah()->linear);
                }

                const Result read = run0(lmp);
                const std::string move = execute(lmp, {
                    "group one id 1",
                    "displace_atoms one move 1e-15 0 0 units box"});
                INFO("move: " << move);
                REQUIRE(move.empty());
                const Result moved = run0(lmp);

                CAPTURE(read.pe_atom, moved.pe_atom, read.press, moved.press);
                CHECK(read.neighbours == moved.neighbours);
                CHECK(std::abs(read.pe_atom - moved.pe_atom) <= 1e-9);
                CHECK(std::abs(read.press - moved.press) <= 1e-6);
            }
        }
    }
}
