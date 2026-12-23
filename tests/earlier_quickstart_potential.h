// SPDX-License-Identifier: LGPL-2.1-or-later
// The Quick Start potential (docs/source/quickstart/pot.tadah) in the form
// of an earlier release, which held the settings of its fit as key lines:
// the potential that tadah train writes holds the keys of its architecture
// alone, and the tests of a configuration of an earlier form that includes
// the Quick Start potential (the form without the block of the retrain of
// the training page) include the potential of that form too.
#ifndef TADAH_TESTS_EARLIER_QUICKSTART_POTENTIAL_H
#define TADAH_TESTS_EARLIER_QUICKSTART_POTENTIAL_H

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace tadah_tests {

/* The text of the Quick Start potential @p shipped in the form of an
 * earlier release: no format line, a training record of its DBFILE line
 * alone ("# DBFILE db.train", the DBFILE line of the DATA block of the
 * record of @p shipped), the key lines of the settings of its fit, each
 * among the key lines in the order of the keys as that release wrote them
 * (outside a DESCRIPTOR block, whose lines stay together), and MODEL with
 * its third value, 1. */
inline std::string earlier_quickstart_potential(const std::string &shipped) {
  std::vector<std::string> fit = {
      "ENERGY            true",
      "ENORM             ATOM",
      "ESIGMA            1",
      "FORCE             false",
      "FSIGMA            0.100000000000000006   0",
      "LAMBDA            9.99999999999999955e-08",
      "OALGO             1",
      "SSIGMA            0.5   0",
      "STRESS            true"};
  // The lines of @p shipped, split at each newline (the piece after the
  // last one is the empty line of a file that ends with one).
  std::vector<std::string> lines(1);
  for (char c : shipped) {
    if (c == '\n')
      lines.emplace_back();
    else
      lines.back() += c;
  }
  std::vector<std::string> earlier;
  std::size_t next = 0;
  bool record = false;
  bool block = false;  // inside DESCRIPTOR ... ENDDESCRIPTOR
  for (std::string line : lines) {
    if (line == "POTENTIAL_FORMAT 1") continue;
    if (line.rfind("# --- training record", 0) == 0 ||
        line.rfind("# --- end of training record", 0) == 0) {
      record = !record;
    } else if (record) {
      std::istringstream text(line.substr(1));
      std::string first, rest;
      if (!(text >> first) || first != "DBFILE") continue;
      std::getline(text, rest);
      line = "# DBFILE" + rest;
    }
    std::istringstream words(line);
    std::string key;
    const bool keyed = (words >> key) && key[0] != '#';
    if (keyed && key == "ENDDESCRIPTOR") {
      block = false;
      earlier.push_back(line);
      continue;
    }
    if (keyed && block) {
      earlier.push_back(line);
      continue;
    }
    if (keyed && key == "DESCRIPTOR") block = true;
    if (keyed) {
      while (next < fit.size() &&
             fit[next].substr(0, fit[next].find(' ')) < key)
        earlier.push_back(fit[next++]);
      if (key == "MODEL")
        line = "MODEL             M_KRR   Kern_Linear   1";
    }
    earlier.push_back(line);
  }
  std::string out;
  for (std::size_t i = 0; i < earlier.size(); ++i)
    out += (i == 0 ? "" : "\n") + earlier[i];
  return out;
}

/* Replaces the file @p path of the working directory, the Quick Start
 * potential or a link to it, by its form of an earlier release. */
inline void write_earlier_quickstart_potential(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  const std::string shipped((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
  in.close();
  std::filesystem::remove(path);  // a link to the shipped file stays
  std::ofstream(path, std::ios::binary)
      << earlier_quickstart_potential(shipped);
}

}  // namespace tadah_tests

#endif  // TADAH_TESTS_EARLIER_QUICKSTART_POTENTIAL_H
