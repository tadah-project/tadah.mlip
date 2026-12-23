// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/fit/run_output.h>

#include <tadah/core/config_lines.h>

#include <filesystem>
#include <stdexcept>
#include <system_error>

#include <unistd.h>

namespace tadah {
namespace mlip {
namespace fit {

namespace {

/* The files of the lines of @p key, each named by its line ("SETFL on line 9
 * of config.train"); a value of no recorded line (a context that a program
 * built) by the key alone. */
void key_reads(const core::Context &configuration,
               const KeyProvenance *provenance, const std::string &key,
               std::vector<FileRead> &out) {
  if (!configuration.has_stored(key))
    return;
  const std::vector<std::string> values = configuration(key);
  const std::vector<core::KeyLine> lines =
      provenance ? provenance->file_key_lines(key)
                 : configuration.key_lines(key);
  std::size_t at = 0;
  for (const core::KeyLine &l : lines)
    for (std::size_t k = 0; k < l.values && at < values.size(); ++k)
      out.push_back({values[at++], key + " on " + l.where});
  for (; at < values.size(); ++at)
    out.push_back({values[at], key});
}

}  // namespace

std::vector<FileRead> configuration_reads(const core::Context &configuration,
                                          const KeyProvenance *provenance,
                                          bool datasets) {
  std::vector<FileRead> out;
  if (provenance) {
    if (!provenance->file_path().empty())
      out.push_back({provenance->file_path(), "the option -c"});
    for (const core::IncludedFile &f : provenance->included_files())
      out.push_back({f.path, core::included_by_text(f.included_by)});
  }
  key_reads(configuration, provenance, "SETFL", out);
  if (datasets)
    key_reads(configuration, provenance, "DBFILE", out);
  return out;
}

std::string outfile_line(const KeyProvenance *provenance, bool fitmode) {
  if (fitmode)
    return "the line OUTFILE in FITMODE";
  // The file of -c is a potential when its own key lines give WEIGHTS.
  if (provenance && !provenance->file_path().empty())
    for (const core::KeyLine &l : provenance->file_key_lines("WEIGHTS"))
      if (l.potential && l.source == provenance->file_path())
        return std::string();
  return "the line OUTFILE of the configuration";
}

void require_output_not_read(const std::string &output,
                             const std::vector<FileRead> &reads,
                             const std::string &line) {
  // The lines of the files the run reads.
  std::string read;
  for (const FileRead &r : reads) {
    std::error_code ec;
    if (!std::filesystem::equivalent(output, r.path, ec))
      continue;
    read += (read.empty() ? "" : "; ") + r.named_by;
  }
  if (read.empty())
    return;
  const std::string way =
      "-o names another file" + (line.empty() ? "" : ", or " + line) + ".";
  throw std::runtime_error("tadah train: the output file " + output +
                           " is also read by this run (" + read +
                           "). A run does not write over a file it reads: " +
                           way);
}

void require_output_creatable(const std::string &output) {
  namespace fs = std::filesystem;
  std::error_code ec;
  // Something at the name, a link that leads nowhere among them: the run
  // opens or replaces it as it is. A path through a file ("pot/x" with a
  // file pot) names nothing.
  if (fs::symlink_status(output, ec).type() != fs::file_type::not_found)
    return;
  const std::string cannot =
      "tadah train: the output file " + output + " cannot be created: ";
  const fs::path dir = fs::path(output).parent_path();
  if (dir.empty()) {
    if (::access(".", W_OK | X_OK) != 0) {
      const fs::path cwd = fs::current_path(ec);
      throw std::runtime_error(cannot + "the working directory '" +
                               (ec ? std::string(".") : cwd.string()) +
                               "' is not writable");
    }
    return;
  }
  const fs::file_status ds = fs::status(dir, ec);
  if (ds.type() == fs::file_type::not_found)
    throw std::runtime_error(cannot + "the directory '" + dir.string() +
                             "' does not exist");
  if (!fs::is_directory(ds))
    throw std::runtime_error(cannot + "'" + dir.string() +
                             "' is not a directory");
  if (::access(dir.c_str(), W_OK | X_OK) != 0)
    throw std::runtime_error(cannot + "the directory '" + dir.string() +
                             "' is not writable");
}

}  // namespace fit
}  // namespace mlip
}  // namespace tadah
