// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/core/potential_format.h>

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/utils.h>

#include <algorithm>
#include <utility>

namespace tadah {
namespace core {

const char *const kPotentialFormatLine = "POTENTIAL_FORMAT 1";

const std::vector<std::string> &potential_keys() {
  static const std::vector<std::string> keys = {
      "ATOM",     "WATOM",    "BIAS",     "NORM",     "INIT2B",   "INITMB",
      "TYPE2B",   "TYPEMB",   "RCTYPE2B", "RCTYPEMB", "RCUT2B",   "RCUTMB",
      "RIN2B",    "RINMB",    "PENV2B",   "PENVMB",   "RCUTENV",  "CGRID2B",  "SGRID2B",  "CGRIDMB",  "SGRIDMB",  "SEMBFUNC",
      "CEMBFUNC", "AMPGRIDMB", "KDEG2B",  "KDEGMB",   "KDEGEMB",  "EMBF0",
      "RHOFORM",  "MPARAMS",  "SBASIS",   "SETFL",    "DIMER",    "EAMFAST",
      "RADTABLES", "CORE",
      "MODEL",    "WEIGHTS",  "BASIS",    "NMEAN",    "NSTDEV",   "LSCALE",
      "ESHIFT",   "POSTERIOR_SVD"};
  return keys;
}

std::string upgraded_path(const std::string &path) {
  const std::size_t slash = path.find_last_of('/');
  const std::size_t name = slash == std::string::npos ? 0 : slash + 1;
  const std::size_t dot = path.find_last_of('.');
  if (dot == std::string::npos || dot <= name)
    return path + ".upgraded";
  return path.substr(0, dot) + ".upgraded" + path.substr(dot);
}

std::string upgrade_command(const std::string &file) {
  return "tadah upgrade -p " + file + " -o " + upgraded_path(file);
}

bool potential_key_line(const std::vector<std::string> &words) {
  if (words.empty()) return false;
  const std::string key = to_upper(words.front());
  if (key == "CONFIG") return true;
  if (key == "MODEL") return words.size() <= 3;
  const std::vector<std::string> &keys = potential_keys();
  return std::find(keys.begin(), keys.end(), key) != keys.end();
}

std::string potential_line_refusal(const std::vector<std::string> &words,
                                   const std::string &at) {
  const std::string key = words.empty() ? std::string()
                                        : to_upper(words.front());
  const auto &blueprint = BlueprintParser::getKeysMapRef();
  const auto info = blueprint.find(key);
  const std::vector<std::string> &settings = run_setting_keys();
  std::string what;
  if (key == "MODEL")
    what = "the third value of MODEL is a setting of a fit";
  else if (key == "FITMODE")
    what = "FITMODE opens the block of a fit";
  else if (info != blueprint.end() && info->second.isRetired())
    what = key + " is a retired key";
  else if (info != blueprint.end() && info->second.isDeprecated())
    what = key + " is a deprecated key";
  else if (std::find(settings.begin(), settings.end(), key) !=
           settings.end())
    what = key + " is a setting of a run";
  else if (info != blueprint.end() && info->second.command_only)
    what = command_key_text(key);
  else
    what = key + " is a setting of a fit";
  return "Key " + key + " on " + at + " is not accepted here: " + what +
         ", and a potential with the line " + kPotentialFormatLine +
         " holds the keys of its model alone. A potential of an earlier "
         "release, a file without the POTENTIAL_FORMAT line, is written in "
         "this format by tadah upgrade";
}

void require_current_potential(const std::vector<LogicalLine> &lines,
                               const std::string &file) {
  // The key lines: the lines outside a DESCRIPTOR block, which its
  // DESCRIPTOR line opens, and in which a line of one word opens a block
  // and an END line closes the innermost.
  std::vector<const LogicalLine *> keys;
  for (std::size_t i = 0, depth = 0; i < lines.size(); ++i) {
    const std::vector<std::string> &w = lines[i].words;
    const std::string first = to_upper(w.front());
    if (depth == 0 && first != "DESCRIPTOR") {
      keys.push_back(&lines[i]);
      continue;
    }
    if (depth == 0)
      ++depth;
    else if (first.rfind("END", 0) == 0 && w.size() == 1)
      --depth;
    else if (w.size() == 1)
      ++depth;
  }
  bool weights = false, formatted = false;
  for (const LogicalLine *l : keys) {
    const std::string key = to_upper(l->words.front());
    weights = weights || key == "WEIGHTS";
    formatted = formatted || key == "POTENTIAL_FORMAT";
  }
  if (!weights) return;
  if (!formatted) throw PotentialWithoutFormatLine(file, "");
  for (const LogicalLine *l : keys)
    if (to_upper(l->words.front()) != "POTENTIAL_FORMAT" &&
        !potential_key_line(l->words))
      throw std::runtime_error(
          potential_line_refusal(l->words, l->origin.text()));
}

namespace {

std::string without_format_line_text(const std::string &file,
                                     const std::string &included_at) {
  return file + (included_at.empty() ? "" : " (" + included_at + ")") +
         " has WEIGHTS and no POTENTIAL_FORMAT line. " +
         upgrade_command(file) + " writes it with the line" +
         (included_at.empty() ? "."
                              : ", and the CONFIG line then names the new "
                                "file.");
}

}  // namespace

PotentialWithoutFormatLine::PotentialWithoutFormatLine(std::string file,
                                                       std::string included_at)
    : std::runtime_error(without_format_line_text(file, included_at)),
      file_(std::move(file)),
      included_at_(std::move(included_at)) {}

} // namespace core
} // namespace tadah
