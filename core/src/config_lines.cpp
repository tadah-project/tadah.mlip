// SPDX-License-Identifier: LGPL-2.1-or-later
#include "tadah/core/config_lines.h"

#include <sstream>
#include <utility>

namespace tadah {
namespace core {

namespace {
/* The blanks of a line: those std::isspace finds in the C locale, as
 * trim() and the words of a line take them. */
const char *const kBlanks = " \t\n\r\f\v";
const char kComment = '#';
const char kContinuation = '\\';

/* @p line cut at its first comment character, without the blanks at its
 * end. */
std::string cut(const std::string &line) {
  const std::string text = line.substr(0, line.find(kComment));
  const std::size_t end = text.find_last_not_of(kBlanks);
  return end == std::string::npos ? std::string() : text.substr(0, end + 1);
}

/* The lines first to last of file, as LineOrigin::lines_text() gives them. */
std::string spanText(const std::string &file, std::size_t first,
                     std::size_t last) {
  std::string out = last > first ? "lines " + std::to_string(first) + " to " +
                                       std::to_string(last)
                                 : "line " + std::to_string(first);
  if (!file.empty()) out += " of " + file;
  return out;
}
}  // namespace

std::string IncludeLine::text() const {
  return key + " on " + spanText(file, first, last);
}

std::string included_by_text(const std::vector<IncludeLine> &chain) {
  if (chain.empty()) return std::string();
  std::string out = chain.back().text();
  for (std::size_t k = chain.size() - 1; k-- > 0;)
    out += ", which " + chain[k].text() + " includes";
  return out;
}

std::string LineOrigin::lines_text() const {
  return spanText(file, first, last);
}

std::string LineOrigin::text() const {
  const std::string by = included_by_text(included_by);
  return lines_text() + (by.empty() ? std::string() : " (" + by + ")");
}

std::vector<LogicalLine> logical_lines(
    const std::vector<std::string> &physical, const std::string &file,
    const std::vector<IncludeLine> &included_by, Continuation continuation) {
  std::vector<LogicalLine> out;
  for (std::size_t i = 0; i < physical.size(); ++i) {
    std::string text = cut(physical[i]);
    if (text.empty()) continue;
    LogicalLine line;
    line.origin.file = file;
    line.origin.first = i + 1;
    line.origin.included_by = included_by;
    while (continuation == Continuation::On && !text.empty() &&
           text.back() == kContinuation) {
      if (i + 1 == physical.size()) {
        line.unfinished = true;
        break;
      }
      text.pop_back();
      text += cut(physical[++i]);
    }
    line.origin.last = i + 1;
    const std::size_t end = text.find_last_not_of(kBlanks);
    text.resize(end == std::string::npos ? 0 : end + 1);
    std::istringstream words(text);
    for (std::string word; words >> word;) line.words.push_back(word);
    if (line.words.empty()) continue;
    line.text = std::move(text);
    out.push_back(std::move(line));
  }
  return out;
}

}  // namespace core
}  // namespace tadah
