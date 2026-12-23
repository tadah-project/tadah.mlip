// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/solvers/retired_environment.h>

#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/nfptarget_registry_gen.h>
#include <tadah/mlip/fit/fitmode.h>
#include <tadah/mlip/fit/fitmode_registry.h>

#include <cstdlib>
#include <string>
#include <vector>

namespace tadah {
namespace solvers {

namespace {

namespace R = nfptarget_registry;
namespace fit = mlip::fit;
using R::BlockId;

const R::Key &key_of(R::KeyId id) {
  return R::kKeys[static_cast<std::size_t>(id)];
}

std::string block_name(BlockId id) {
  for (const R::Block &b : R::kBlocks)
    if (b.id == id)
      return std::string(b.name);
  return std::string();
}

/* The blocks beside the top level where a line of a setting of the target
 * file stands, in the order a refusal names them. */
constexpr BlockId kBlocks[] = {BlockId::OBJECTIVE, BlockId::SOLVER};

/* The name under which the line of @p key stands in the block @p block:
 * its own where the key stands there, or that of a key of the block that
 * is its alias (SCALE in SOLVER for OPTIM_SCALE); empty for none. */
std::string name_in(const R::Key &key, BlockId block) {
  if (key.blocks & R::block_bit(block))
    return std::string(key.name);
  for (const R::Key &k : R::kKeys)
    if (k.has_alias && k.alias_of == key.id &&
        (k.blocks & R::block_bit(block)))
      return std::string(k.name);
  return std::string();
}

/* ", in place of BUMPGATE CANDIDATE on line 18 of nested.train" for a
 * line @p line of the file; empty for none, or for a default. */
std::string in_place_of(const fit::SettingLine *line) {
  if (!line || line->source != fit::Source::Line)
    return std::string();
  std::string text = line->key;
  for (const std::string &v : line->values)
    text += " " + v;
  return ", in place of " + text + " on " + line->origin.text();
}

/* Where the line @p line of the key @p key stands in the FITMODE block
 * @p fm: "the line BUMPGATE STRICT in the OBJECTIVE block of STAGE2". */
std::string fitmode_place(const fit::FitMode &fm, const R::Key &key,
                          const std::string &value) {
  const std::string name(key.name);
  const std::string fitmode = fm.completed.name;
  if (fit::program_registry().key(name, fitmode))
    return "the line " + name + " " + value + " directly in " + fitmode +
           in_place_of(fm.completed.line(name));
  // The last stage of the strategy, the stage of the target file.
  const fit::CompletedBlock &stage =
      fm.completed.blocks[fm.stages.rbegin()->second.block];
  for (BlockId id : kBlocks) {
    const std::string there = name_in(key, id);
    if (there.empty())
      continue;
    const std::string block = block_name(id);
    const std::string line = there + " " + value;
    const fit::CompletedBlock *b = stage.block(block);
    if (b && b->source == fit::Source::Line)
      return "the line " + line + " in the " + block + " block of " +
             stage.name + in_place_of(b->line(there));
    return "the lines " + block + ", " + line + ", END" + block +
           " inside " + stage.name + ", which opens on " +
           stage.origin.text();
  }
  return "the line " + name + " " + value + " in " + stage.name;
}

/* Where the line of the key @p key stands in the target file of
 * @p targets: "the line BUMPGATE STRICT in the target file". */
std::string target_place(const NFPTargets &targets, const R::Key &key,
                         const std::string &value) {
  for (BlockId id : kBlocks) {
    const bool held = id == BlockId::OBJECTIVE ? targets.objective_block
                                               : targets.solver_block;
    const std::string there = name_in(key, id);
    if (held && !there.empty())
      return "the line " + there + " " + value + " in the " + block_name(id) +
             " block of the target file";
  }
  return "the line " + std::string(key.name) + " " + value +
         " in the target file";
}

}  // namespace

std::string retired_environment_refusal(const std::string &command,
                                        const NFPTargets &targets,
                                        const mlip::fit::FitMode *fitmode) {
  std::string out;
  for (const R::Env &e : R::kEnvs) {
    const char *set = std::getenv(std::string(e.name).c_str());
    if (!set || !*set)
      continue;
    const R::Key &key = key_of(e.key);
    const std::string home = fitmode && !fitmode->stages.empty()
                                 ? fitmode_place(*fitmode, key, set)
                                 : target_place(targets, key, set);
    out += (out.empty() ? "" : "\n") +
           R::fill(e.msg, {{"what", command}, {"home", home}});
  }
  return out;
}

}  // namespace solvers
}  // namespace tadah
