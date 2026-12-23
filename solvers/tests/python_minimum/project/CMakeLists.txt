# SPDX-License-Identifier: LGPL-2.1-or-later
# Throw-away project driven by ../check_python_minimum.cmake: it finds the
# Python interpreter exactly as HPO's tests do, with HPO's own
# cmake/solvers_test_python.cmake, and reports what it found.
cmake_minimum_required(VERSION 3.20)
project(solvers_test_python_minimum_case NONE)

include("${SOLVERS_TEST_PYTHON}")
message(STATUS "SOLVERS_TEST_PYTHON_FOUND ${Python3_EXECUTABLE} ${Python3_VERSION}")
