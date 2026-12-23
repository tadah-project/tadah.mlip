// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/retired_command.h>

#include <tadah/core/config_lines.h>
#include <tadah/core/potential_format.h>
#include <tadah/core/utils.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/fit/writer.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/potential_upgrade.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

#include <unistd.h>

namespace tadah {
namespace mlip {

namespace {

namespace fs = std::filesystem;

/* The name of the printed configuration that the message names. */
const char *const kSaved = "nested.train";

/* Prints nothing on std::cout and std::cerr while it lives: the parse and
 * the checks of tadah train print their warnings there. */
class Quiet {
public:
  Quiet()
      : out_(std::cout.rdbuf(sink_.rdbuf())),
        err_(std::cerr.rdbuf(sink_.rdbuf())) {}
  ~Quiet() {
    std::cout.rdbuf(out_);
    std::cerr.rdbuf(err_);
  }
  Quiet(const Quiet &) = delete;
  Quiet &operator=(const Quiet &) = delete;

private:
  std::ostringstream sink_;
  std::streambuf *out_;
  std::streambuf *err_;
};

/* The command line of the blueprint task @p task (TRAIN) with -c @p file
 * alone. */
class FileCommand : public ITaskInput {
public:
  FileCommand(std::string task, std::string file)
      : task_(std::move(task)), file_(std::move(file)) {}
  std::string getTaskName() const override { return task_; }
  std::unordered_map<std::string, std::vector<std::string>>
  getKeyValueData() const override {
    return {{"CONFIG", {file_}}};
  }

private:
  std::string task_;
  std::string file_;
};

/* A directory of its own in the temporary directory, removed with what it
 * holds when it goes; the refusal of the command @p command ("tadah hpo")
 * names it when it cannot be made. */
class ScratchDir {
public:
  explicit ScratchDir(const std::string &command) {
    const fs::path base = fs::temp_directory_path();
    std::string name = (base / "tadah_printed_XXXXXX").string();
    if (!::mkdtemp(&name[0]))
      throw std::runtime_error(
          command + ": no directory can be made in " + base.string() +
          " to check the printed configuration: " + std::strerror(errno));
    path_ = name;
  }
  ~ScratchDir() {
    std::error_code ec;
    fs::remove_all(path_, ec);
  }
  ScratchDir(const ScratchDir &) = delete;
  ScratchDir &operator=(const ScratchDir &) = delete;
  const fs::path &path() const { return path_; }

private:
  fs::path path_;
};

/* The lines of the file @p file that @p text names, as an error names a
 * line (core::LineOrigin::lines_text(): "line 30 of FILE", "lines 30 to 31
 * of FILE"). */
std::set<std::size_t> named_lines(const std::string &text,
                                  const std::string &file) {
  // The number that ends at @p end of the text (0 for none), and where it
  // starts.
  const auto number_before = [&text](std::size_t end, std::size_t &start) {
    start = end;
    while (start > 0 &&
           std::isdigit(static_cast<unsigned char>(text[start - 1])))
      --start;
    return start == end ? std::size_t(0)
                        : static_cast<std::size_t>(
                              std::stoul(text.substr(start, end - start)));
  };
  std::set<std::size_t> out;
  const std::string of = " of " + file, to = " to ";
  for (std::size_t at = text.find(of); at != std::string::npos;
       at = text.find(of, at + of.size())) {
    std::size_t start = 0, before = 0;
    const std::size_t last = number_before(at, start);
    std::size_t first = last;
    if (start >= to.size() &&
        text.compare(start - to.size(), to.size(), to) == 0 &&
        number_before(start - to.size(), before) > 0)
      first = number_before(start - to.size(), before);
    for (std::size_t n = first; last > 0 && n <= last; ++n)
      out.insert(n);
  }
  return out;
}

/* What the command that runs the configuration @p written refuses of it,
 * saved as the file kSaved: the refusal of @p check, which reads the saved
 * file (for tadah train its parse and the checks of its FITMODE block,
 * fit::fitmode_input(), which a run makes before its first stage), as it
 * names that file; empty for none. A potential of an earlier release that
 * the text names by its upgraded file (WrittenConfiguration::upgraded),
 * which tadah upgrade writes first, is read as that command writes it,
 * when no file of that name stands yet. @p lines: the lines of the text
 * that the refusal names, from 1. Nothing is printed; @p command, the
 * retired command or the command of the retired option, names the
 * scratch directory that cannot be made. */
std::string printed_refusal(const fit::WrittenConfiguration &written,
                            const std::string &command,
                            const std::function<void(const std::string &)> &check,
                            std::set<std::size_t> &lines) {
  const ScratchDir dir(command);
  const std::string file = (dir.path() / kSaved).string();
  std::string refusal;
  // Each upgraded file that does not stand yet, and where it is written.
  std::vector<std::pair<std::string, std::string>> upgraded;
  {
    const Quiet quiet;
    try {
      for (std::size_t k = 0; k < written.upgraded.size(); ++k) {
        const std::string named = core::upgraded_path(written.upgraded[k]);
        std::error_code ec;
        if (fs::exists(named, ec))
          continue;
        const std::string at =
            (dir.path() / ("upgraded_" + std::to_string(k) + ".tadah"))
                .string();
        std::ofstream(at) << upgrade_potential(written.upgraded[k], named).text;
        upgraded.emplace_back(named, at);
      }
      std::string text;
      for (const fit::WrittenLine &l : written.lines) {
        std::string line = l.text;
        std::istringstream words(line);
        std::string key;
        words >> key;
        if (core::to_upper(key) == "CONFIG")
          for (const auto &u : upgraded) {
            const std::size_t at = line.find(u.first, key.size());
            if (at != std::string::npos) {
              line.replace(at, u.first.size(), u.second);
              break;
            }
          }
        text += line + "\n";
      }
      std::ofstream out(file);
      out << text;
      out.close();
      if (!out)
        throw std::runtime_error(command + ": " + file +
                                 " cannot be written to check the printed "
                                 "configuration");
      check(file);
    } catch (const std::exception &e) {
      refusal = e.what();
    }
  }
  lines = named_lines(refusal, file);
  const auto replace_all = [&refusal](const std::string &from,
                                      const std::string &to) {
    for (std::size_t at = refusal.find(from); at != std::string::npos;
         at = refusal.find(from, at + to.size()))
      refusal.replace(at, from.size(), to);
  };
  replace_all(file, kSaved);
  for (const auto &u : upgraded)
    replace_all(u.second, u.first);
  return refusal;
}

/* The line @p origin by its key, the first word of the line, in upper
 * case: "OPTIM on line 2 of config.hpo". A physical line of a line
 * continued with a backslash, as the writer reads its file
 * (fit::write_configuration()), names the whole line, by its key and all
 * its physical lines: "OPTIM on lines 2 to 3 of config.hpo". A line that
 * no line of its file holds (a comment) is named by its first word; a line
 * whose file does not open by its place alone. */
std::string line_named(const core::LineOrigin &origin) {
  std::ifstream in(origin.file);
  std::vector<std::string> physical;
  for (std::string line; std::getline(in, line);)
    physical.push_back(line);
  for (const core::LogicalLine &l :
       core::logical_lines(physical, origin.file, origin.included_by,
                           core::Continuation::On))
    if (l.origin.first <= origin.first && origin.first <= l.origin.last)
      return core::to_upper(l.words.front()) + " on " + l.origin.text();
  std::string key;
  if (origin.first >= 1 && origin.first <= physical.size())
    std::istringstream(physical[origin.first - 1]) >> key;
  return key.empty() ? origin.text()
                     : core::to_upper(key) + " on " + origin.text();
}

/* The text with its whitespace runs made single blanks, trimmed. */
std::string one_line(const std::string &text) {
  std::string out;
  bool blank = false;
  for (char ch : text) {
    if (ch == ' ' || ch == '\n' || ch == '\t' || ch == '\r') {
      blank = !out.empty();
      continue;
    }
    if (blank)
      out += ' ';
    blank = false;
    out += ch;
  }
  return out;
}

/* The key of the option @p option: the last word of its name, upper case
 * ("HPO.input.config" -> "CONFIG"). */
std::string key_of(const core::BlueprintKey &option) {
  const std::size_t dot = option.keyName.rfind('.');
  return core::to_upper(dot == std::string::npos
                            ? option.keyName
                            : option.keyName.substr(dot + 1));
}

/* The option of @p task whose long or short flag is @p flag; null for
 * none. */
const core::BlueprintKey *option_of(const core::BlueprintTask &task,
                                    const std::string &flag) {
  const auto is = [&](const core::BlueprintKey &k) {
    return !k.cli_long_flag.empty() &&
           (k.cli_long_flag == flag || k.cli_short_flag == flag);
  };
  for (const core::BlueprintKey &k : task.blueprintKeys)
    if (is(k))
      return &k;
  for (const core::BlueprintKeyGroup &g : task.groups)
    for (const core::BlueprintKey &k : g.blueprintKeys)
      if (is(k))
        return &k;
  return nullptr;
}

/* Whether @p word is an option rather than a value: a number is a value. */
bool is_option(const std::string &word) {
  return word.size() > 1 && word[0] == '-' &&
         !std::isdigit(static_cast<unsigned char>(word[1])) && word[1] != '.';
}

/* "a", "a and b", "a, b and c". */
std::string listing(const std::vector<std::string> &items) {
  std::string out;
  for (std::size_t i = 0; i < items.size(); ++i)
    out += (i == 0 ? "" : i + 1 == items.size() ? " and " : ", ") + items[i];
  return out;
}

}  // namespace

std::string printed_configuration_end(
    const fit::WrittenConfiguration &written, const std::string &command,
    const std::string &runs, const std::string &run,
    const std::function<void(const std::string &)> &check) {
  std::set<std::size_t> refused;
  const std::string refusal = printed_refusal(written, command, check, refused);
  if (refusal.empty())
    return std::string("Saved as a file, for example ") + kSaved + ", " +
           runs + run;
  // The lines of the files of the command line that the refused lines of
  // the text hold.
  std::vector<std::string> lines;
  for (const std::size_t n : refused)
    if (n >= 1 && n <= written.lines.size())
      for (const core::LineOrigin &o : written.lines[n - 1].from) {
        const std::string line = line_named(o);
        if (std::find(lines.begin(), lines.end(), line) == lines.end())
          lines.push_back(line);
      }
  return (lines.empty() ? std::string()
                        : "It cannot carry over " + listing(lines) + ". ") +
         "Saved as a file, for example " + kSaved + ", it is refused by " +
         run + ": " + refusal;
}

const core::BlueprintTask *retired_command(const std::string &word) {
  const auto &retired = core::BlueprintParser::getRetiredTasksMapRef();
  const auto found = retired.find(core::to_upper(word));
  return found == retired.end() ? nullptr : &found->second;
}

std::map<std::string, std::vector<std::string>>
command_line_keys(const core::BlueprintTask &task,
                  const std::vector<std::string> &args) {
  std::map<std::string, std::vector<std::string>> keys;
  for (std::size_t i = 0; i < args.size(); ++i) {
    std::string flag = args[i];
    std::vector<std::string> values;
    const std::size_t eq = flag.find('=');
    if (flag.rfind("--", 0) == 0 && eq != std::string::npos) {
      values.push_back(flag.substr(eq + 1));
      flag = flag.substr(0, eq);
    }
    const core::BlueprintKey *option = option_of(task, flag);
    if (!option)
      throw std::invalid_argument(args[i]);
    const bool boolean = option->value_N.size() == 1 &&
                         !option->value_type.empty() &&
                         option->value_type[0] == "BOOL";
    if (boolean) {
      values = {"true"};
    } else {
      const std::size_t most =
          option->value_N.empty()
              ? 1
              : static_cast<std::size_t>(std::abs(option->value_N[0]));
      while (values.size() < most && i + 1 < args.size() &&
             !is_option(args[i + 1]))
        values.push_back(args[++i]);
    }
    keys[key_of(*option)] = values;
  }
  return keys;
}

RetiredCommandRefusal retired_command_refusal(
    const core::BlueprintTask &task,
    const std::map<std::string, std::vector<std::string>> &keys) {
  std::string command = "tadah " + core::to_lower(task.taskName);
  std::replace(command.begin(), command.end(), '.', ' ');
  RetiredCommandRefusal out;
  out.message = command + " is retired: " + one_line(task.retired.reason) +
                " Replaced by: ";
  // The files of the command line, in the order of the entry: the
  // configuration, the target file and the validation configuration.
  std::vector<std::string> files;
  for (const std::string &name : task.retired.files) {
    const auto given = keys.find(core::to_upper(name));
    files.push_back(given == keys.end() || given->second.empty()
                        ? std::string()
                        : given->second.front());
  }
  if (files.size() < 2 || files[0].empty() || files[1].empty()) {
    out.message += one_line(task.retired.replacement) + ".";
    return out;
  }
  fit::WriterInput input;
  input.configuration = files[0];
  input.target = files[1];
  if (files.size() > 2)
    input.validation = files[2];
  // The options that set a key, and a file option given more than one
  // file, which the parse of the command refuses as it did (two validation
  // configurations).
  for (const auto &k : keys) {
    const auto file =
        std::find_if(task.retired.files.begin(), task.retired.files.end(),
                     [&](const std::string &f) {
                       return core::to_upper(f) == k.first;
                     });
    if (file == task.retired.files.end()) {
      input.options[k.first] = k.second;
    } else if (k.second.size() > 1) {
      input.options[k.first] = k.second;
      if (file - task.retired.files.begin() == 2)
        input.validation.clear();
    }
  }
  const fit::WrittenConfiguration written = fit::write_configuration(input);
  out.text = written.text();
  std::vector<std::string> named;
  for (const std::string &f : files)
    if (!f.empty())
      named.push_back(f);
  const std::string train = std::string("tadah train ") +
                            (written.dry_run ? "--dry-run " : "") + "-c " +
                            kSaved;
  out.message += "the configuration printed on standard output, which is " +
                 listing(named) + " in the current format. ";
  // The potentials of an earlier release that it includes by their
  // upgraded files, and the command that writes each.
  const std::string upgrade = fit::upgrade_sentence(written);
  if (!upgrade.empty())
    out.message += upgrade + ". ";
  // tadah train reads it before its first stage: its parse and the checks
  // of its FITMODE block.
  out.message += printed_configuration_end(
      written, command, "it runs with: ", train, [](const std::string &file) {
        const std::vector<Task> tasks =
            TaskFactory().createTasksFromInput(FileCommand("TRAIN", file));
        const Task &task = tasks.front();
        fit::fitmode_input(task.getTrees(), task.getContext(),
                           task.getKeyProvenance(), fit::program_registry());
      });
  return out;
}

}  // namespace mlip
}  // namespace tadah
