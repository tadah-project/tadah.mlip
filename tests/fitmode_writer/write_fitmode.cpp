// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah_write_fitmode: writes a configuration of today's form, a plain fit
// of tadah train, in the current form with its FITMODE block
// (tadah::mlip::fit::write_configuration). A program of the test tree, not
// installed: it converts the inputs of the repository.
//
//   tadah_write_fitmode [--map MAP] CONFIGURATION OUTPUT [TARGET [VALIDATION]]
//
// CONFIGURATION is read as tadah train -c reads it, in the working
// directory; OUTPUT receives the text. With TARGET, the files of a nested
// fit, read as tadah hpo -c CONFIGURATION --hpotarget TARGET [--validation
// VALIDATION] reads them, in a build with the module of nested fitting.
// With --map, MAP receives the map of the written lines
// (WrittenLine::from): for each line of OUTPUT, in order, one line of its
// number in OUTPUT, from 1, then for each line of today's files that it
// holds or converts its file, its first and its last physical line, each
// field after a tab; a line of the block itself is its number alone.
// Exit status 0; 1 with today's refusal of the configuration on standard
// error, and neither OUTPUT nor MAP written; 2 for other arguments, and in
// the MPI build (TADAH_SOLVERS_MPI) for an MPI library without
// MPI_THREAD_MULTIPLE.
#include <tadah/mlip/fit/writer.h>
#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/solvers/engines/all_engines.h>
#endif

#include <cstddef>
#include <exception>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#ifdef TADAH_SOLVERS_MPI
#include <mpi.h>

#include <cstdio>
#endif

static int write_fitmode(int argc, char **argv) {
#ifdef TADAH_ENABLE_SOLVERS
  const std::size_t most = 4;
  tadah::solvers::engines::registerAllSolversEngines();
#else
  const std::size_t most = 2;
#endif
  std::vector<std::string> args;
  std::string map;
  bool usage = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--map" && i + 1 < argc && map.empty())
      map = argv[++i];
    else if (a.rfind("--", 0) == 0)
      usage = true;
    else
      args.push_back(a);
  }
  if (usage || args.size() < 2 || args.size() > most) {
    std::cerr << "usage: tadah_write_fitmode [--map MAP] CONFIGURATION OUTPUT"
              << (most > 2 ? " [TARGET [VALIDATION]]" : "") << "\n";
    return 2;
  }
  try {
    tadah::mlip::fit::WriterInput input;
    input.configuration = args[0];
    if (args.size() > 2)
      input.target = args[2];
    if (args.size() > 3)
      input.validation = args[3];
    const tadah::mlip::fit::WrittenConfiguration written =
        tadah::mlip::fit::write_configuration(input);
    std::ofstream out(args[1]);
    out << written.text();
    out.close();
    if (!out) {
      std::cerr << "tadah_write_fitmode: cannot write " << args[1] << "\n";
      return 1;
    }
    if (!map.empty()) {
      std::ofstream m(map);
      for (std::size_t n = 0; n < written.lines.size(); ++n) {
        m << n + 1;
        for (const auto &o : written.lines[n].from)
          m << '\t' << o.file << '\t' << o.first << '\t' << o.last;
        m << '\n';
      }
      m.close();
      if (!m) {
        std::cerr << "tadah_write_fitmode: cannot write " << map << "\n";
        return 1;
      }
    }
  } catch (const std::exception &e) {
    std::cerr << "ERROR: " << e.what() << "\n";
    return 1;
  }
  return 0;
}

int main(int argc, char **argv) {
#ifdef TADAH_SOLVERS_MPI
  // The MPI build creates every LAMMPS instance on MPI_COMM_SELF, which
  // needs an initialised MPI: a target file with a PC_LAMMPS line creates
  // one when it is read. One rank with MPI_THREAD_MULTIPLE and the topology
  // framework touched once, as tadah starts. Without it such a target file
  // aborts the program ("MPI_Comm_rank() function was called before
  // MPI_INIT").
  int provided = 0;
  MPI_Init_thread(&argc, &argv, MPI_THREAD_MULTIPLE, &provided);
  if (provided < MPI_THREAD_MULTIPLE) {
    std::fprintf(stderr, "tadah_write_fitmode: the MPI library provides "
                         "thread level %d < MPI_THREAD_MULTIPLE\n", provided);
    MPI_Finalize();
    return 2;
  }
  {
    int dims[1] = {1}, periods[1] = {0};
    MPI_Comm cart = MPI_COMM_NULL;
    MPI_Cart_create(MPI_COMM_SELF, 1, dims, periods, 0, &cart);
    if (cart != MPI_COMM_NULL) MPI_Comm_free(&cart);
  }
  const int status = write_fitmode(argc, argv);
  MPI_Finalize();
  return status;
#else
  return write_fitmode(argc, argv);
#endif
}
