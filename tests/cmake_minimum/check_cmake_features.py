#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The repository states one minimum CMake, and no CMake file needs a newer one
or defines a function with the name of a CMake command.

    check_cmake_features.py <root of the repository>

The minimum is the cmake_minimum_required() of the root CMakeLists.txt.
Every CMake file of the repository -- each CMakeLists.txt, *.cmake and
*.cmake.in below the root, but for vendored code (a directory `external`),
`.git` and build trees (a directory that holds a CMakeCache.txt, and `_deps`)
-- is checked for three things.

1. Each cmake_minimum_required() in it states that minimum: the build files
   of the modules, the build support, the LAMMPS integration, the scripts
   that the tests run and the throw-away projects that those scripts write
   (a declaration inside a quoted or bracket argument counts). A file that
   states less promises a build that nothing tests; one that states more
   stops on a CMake that the installation page accepts.

2. It uses nothing that CMake added after the minimum: a command,
   sub-command, keyword, command-line option, test property or generator
   expression of the table below, which gives the version that added each.
   Such a use fails on the minimum CMake, or is ignored there, and nothing
   says why ("Unknown argument --fresh"; a test property that CTest does
   not know is set and never read). A use in a comment (a line comment or a
   bracket comment) does not count, nor does a command named inside a
   quoted argument (a message's text); a command-line option, a keyword and
   a generator expression count quoted or not.

3. No *.cmake or *.cmake.in file defines a function() or macro() with the
   name of a CMake command (a definition inside a quoted or bracket argument
   counts: a test writes scripts that way). Any such file may run as a
   script (`cmake -P`), and in script mode CMake 3.20 refuses a function
   named add_test or set_tests_properties ("Built-in flow control command
   cannot be overridden"), which later versions accept. A CMakeLists.txt is
   a build file, where the definition is accepted, and is not checked. A
   check that needs the calls of such a command records them with a function
   of its own name (tests/catch_discovery/rename_calls.cmake).

Each finding is reported as
``<path>:<line>: cmake_minimum_required(VERSION <v>): the repository states <m>``
or
``<path>:<line>: <feature> needs CMake <v>; the repository states <m>``
or ``<path>:<line>: function(<name>) defines a CMake command; ...``,
and the exit status is 1; otherwise the files checked are counted and the
status is 0 (a run that finds no file, or no minimum in the root
CMakeLists.txt, fails).
"""

import os
import re
import sys

# (pattern, CMake version that added it, what it is). A pattern that starts
# with COMMAND is a command, looked for outside quoted arguments; the others
# (an option, a keyword, a generator expression) are looked for in quoted
# arguments too.
COMMAND = r"(?<![A-Za-z0-9_])"
FEATURES = [
    (r"--toolchain\b", (3, 21), "cmake --toolchain"),
    (r"--output-junit\b", (3, 21), "ctest --output-junit"),
    (r"\bPROJECT_IS_TOP_LEVEL\b", (3, 21), "PROJECT_IS_TOP_LEVEL"),
    (r"\$<TARGET_RUNTIME_DLLS\b", (3, 21), "$<TARGET_RUNTIME_DLLS:...>"),
    (COMMAND + r"file\s*\(\s*COPY_FILE\b", (3, 21), "file(COPY_FILE)"),
    (r"\bENVIRONMENT_MODIFICATION\b", (3, 22), "test property ENVIRONMENT_MODIFICATION"),
    (r"\bFILE_SET\b", (3, 23), "FILE_SET (target_sources, install)"),
    (r"--fresh\b", (3, 24), "cmake --fresh"),
    (r"\bOVERRIDE_FIND_PACKAGE\b", (3, 24), "FetchContent_Declare(OVERRIDE_FIND_PACKAGE)"),
    (r"\bFIND_PACKAGE_ARGS\b", (3, 24), "FetchContent_Declare(FIND_PACKAGE_ARGS)"),
    (r"\bCMAKE_FIND_PACKAGE_REDIRECTS_DIR\b", (3, 24), "CMAKE_FIND_PACKAGE_REDIRECTS_DIR"),
    (r"\bCMAKE_PROJECT_TOP_LEVEL_INCLUDES\b", (3, 24), "CMAKE_PROJECT_TOP_LEVEL_INCLUDES"),
    (r"\bPATH_EQUAL\b", (3, 24), "if(PATH_EQUAL)"),
    (r"\$<PATH:", (3, 24), "$<PATH:...>"),
    (r"\$<LINK_(LIBRARY|GROUP):", (3, 24), "$<LINK_LIBRARY:...> and $<LINK_GROUP:...>"),
    (COMMAND + r"block\s*\(", (3, 25), "block()"),
    (COMMAND + r"return\s*\(\s*PROPAGATE\b", (3, 25), "return(PROPAGATE)"),
    (r"--workflow\b", (3, 25), "cmake --workflow"),
    (r"-E\s+env\s+--modify\b", (3, 25), "cmake -E env --modify"),
    (r"\$<BUILD_LOCAL_INTERFACE:", (3, 26), "$<BUILD_LOCAL_INTERFACE:...>"),
    (r"-E\s+copy_directory_if_different\b", (3, 26), "cmake -E copy_directory_if_different"),
    (COMMAND + r"message\s*\(\s*CONFIGURE_LOG\b", (3, 26), "message(CONFIGURE_LOG)"),
    (r"\$<LIST:", (3, 27), "$<LIST:...>"),
    (r"\bTIMEOUT_SIGNAL_(NAME|GRACE_PERIOD)\b", (3, 27), "test property TIMEOUT_SIGNAL_*"),
    (r"\bIS_(READABLE|WRITABLE|EXECUTABLE)\b", (3, 29), "if(IS_READABLE), if(IS_WRITABLE), if(IS_EXECUTABLE)"),
]

# The commands of CMake 4.2 (cmake --help-command-list), lower case: those of
# the minimum and later ones, which a script must not define either.
COMMANDS = frozenset((
    "add_compile_definitions add_compile_options add_custom_command "
    "add_custom_target add_definitions add_dependencies "
    "add_executable add_library add_link_options add_subdirectory "
    "add_test aux_source_directory block break build_command "
    "build_name cmake_file_api cmake_host_system_information "
    "cmake_instrumentation cmake_language cmake_minimum_required "
    "cmake_parse_arguments cmake_path cmake_pkg_config cmake_policy "
    "configure_file continue create_test_sourcelist ctest_build "
    "ctest_configure ctest_coverage ctest_empty_binary_directory "
    "ctest_memcheck ctest_read_custom_files ctest_run_script "
    "ctest_sleep ctest_start ctest_submit ctest_test ctest_update "
    "ctest_upload define_property else elseif enable_language "
    "enable_testing endblock endforeach endfunction endif endmacro "
    "endwhile exec_program execute_process export "
    "export_library_dependencies file find_file find_library "
    "find_package find_path find_program fltk_wrap_ui foreach "
    "function get_cmake_property get_directory_property "
    "get_filename_component get_property get_source_file_property "
    "get_target_property get_test_property if include "
    "include_directories include_external_msproject include_guard "
    "include_regular_expression install install_files "
    "install_programs install_targets link_directories link_libraries "
    "list load_cache load_command macro make_directory "
    "mark_as_advanced math message option output_required_files "
    "project qt_wrap_cpp qt_wrap_ui remove remove_definitions return "
    "separate_arguments set set_directory_properties set_property "
    "set_source_files_properties set_target_properties "
    "set_tests_properties site_name source_group string "
    "subdir_depends subdirs target_compile_definitions "
    "target_compile_features target_compile_options "
    "target_include_directories target_link_directories "
    "target_link_libraries target_link_options "
    "target_precompile_headers target_sources try_compile try_run "
    "unset use_mangled_mesa utility_source variable_requires "
   "variable_watch while write_file"
).split())
# A function() or macro() that starts a line, or a quoted or bracket argument
# (a script that a test writes), or follows the escape of a line break in
# one.
DEFINITION = re.compile(
    r"(?:^|[\s\"\[]|\\n)(function|macro)\s*\(\s*([A-Za-z_][A-Za-z0-9_]*)",
    re.IGNORECASE)

MINIMUM = re.compile(r"\bcmake_minimum_required\s*\(\s*VERSION\s+([0-9]+(?:\.[0-9]+)*)")
BRACKET_COMMENT = re.compile(r"#\[(=*)\[")
# Directories that hold no file of the repository's own build.
SKIPPED_DIRECTORIES = (".git", "external", "_deps")


def code_lines(path):
    """(line number, code) of each line of the file: the line without its
    comments. A line comment runs from a '#' outside a quoted argument, at
    the start of the line or after a blank (a '#' inside an unquoted
    argument, as in a regular expression, is kept), to the end of the line;
    a bracket comment, '#[[' or '#[==[' in the same place, to its ']]' or
    ']==]', on that line or a later one."""
    closing = None
    with open(path, encoding="utf-8") as f:
        for number, line in enumerate(f, start=1):
            code = []
            quoted = False
            prev = " "
            i = 0
            while i < len(line):
                if closing is not None:
                    end = line.find(closing, i)
                    if end < 0:
                        break
                    i = end + len(closing)
                    closing = None
                    prev = " "
                    continue
                ch = line[i]
                if ch == '"' and prev != "\\":
                    quoted = not quoted
                elif ch == "#" and not quoted and prev in " \t":
                    m = BRACKET_COMMENT.match(line, i)
                    if m is None:
                        break
                    closing = "]" + m.group(1) + "]"
                    i = m.end()
                    continue
                code.append(ch)
                prev = ch
                i += 1
            yield number, "".join(code)


def unquoted(code):
    """`code` with the text of its quoted arguments blanked out."""
    out = []
    quoted = False
    prev = " "
    for ch in code:
        if ch == '"' and prev != "\\":
            quoted = not quoted
            out.append(ch)
        else:
            out.append(" " if quoted else ch)
        prev = ch
    return "".join(out)


def version(text):
    return tuple(int(x) for x in text.split("."))


def shown(v):
    return ".".join(str(x) for x in v)


def cmake_files(root):
    """The CMake files of the repository, the root CMakeLists.txt first."""
    files = []
    for dirpath, dirnames, names in os.walk(root):
        dirnames[:] = sorted(
            d for d in dirnames
            if d not in SKIPPED_DIRECTORIES
            and not os.path.isfile(os.path.join(dirpath, d, "CMakeCache.txt")))
        for n in sorted(names):
            if n == "CMakeLists.txt" or n.endswith(".cmake") or n.endswith(".cmake.in"):
                files.append(os.path.join(dirpath, n))
    first = os.path.join(root, "CMakeLists.txt")
    return [first] + [f for f in files if f != first]


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: check_cmake_features.py <root of the repository>")
    root = os.path.abspath(sys.argv[1])
    files = cmake_files(root)
    if not os.path.isfile(files[0]) or len(files) < 2:
        print("FAIL: no CMake files found under " + root)
        return 1
    stated = [MINIMUM.search(code) for _, code in code_lines(files[0])]
    stated = [m.group(1) for m in stated if m]
    if not stated:
        print("FAIL: CMakeLists.txt states no minimum (cmake_minimum_required(VERSION ...))")
        return 1
    minimum = version(stated[0])
    problems = []
    for path in files:
        rel = os.path.relpath(path, root)
        for number, code in code_lines(path):
            for m in MINIMUM.finditer(code):
                if version(m.group(1)) != minimum:
                    problems.append(
                        "%s:%d: cmake_minimum_required(VERSION %s): the repository states %s"
                        % (rel, number, m.group(1), shown(minimum)))
            if not path.endswith("CMakeLists.txt"):
                for m in DEFINITION.finditer(code):
                    if m.group(2).lower() in COMMANDS:
                        problems.append(
                            "%s:%d: %s(%s) defines a CMake command; CMake "
                            "%s refuses that in a script run with cmake -P"
                            % (rel, number, m.group(1), m.group(2),
                               shown(minimum)))
            bare = unquoted(code)
            for pattern, needs, what in FEATURES:
                text = bare if pattern.startswith(COMMAND) else code
                if needs > minimum and re.search(pattern, text):
                    problems.append(
                        "%s:%d: %s needs CMake %s; the repository states %s"
                        % (rel, number, what, shown(needs), shown(minimum)))
    for p in problems:
        print(p)
    if problems:
        print("FAIL: %d place(s) that state another minimum CMake than the root "
              "CMakeLists.txt, use what CMake added after it, or define a "
              "CMake command" % len(problems))
        return 1
    print("checked %d CMake files: each states CMake %s where it states a "
          "minimum, none uses what CMake added later and none defines a "
          "CMake command"
          % (len(files), shown(minimum)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
