// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_TESTS_INTEGER_FROM_CHARS_H
#define TADAH_TESTS_INTEGER_FROM_CHARS_H

/* The standard library as a source finds it where std::from_chars reads
 * integers only (libc++ before 20): included before the source
 * (check_from_chars.py), it makes every from_chars of the source one that
 * is deleted for float, double and long double, and takes away the macro
 * __cpp_lib_to_chars, by which a library says that it has them. */

// The headers that define the macro, <version> since C++20.
#if __has_include(<version>)
#include <version>
#endif
#include <charconv>
#include <type_traits>

#undef __cpp_lib_to_chars

namespace std {

template <class T>
enable_if_t<is_integral<T>::value, from_chars_result>
from_chars_of_integers(const char *first, const char *last, T &value,
                       int base = 10) {
  return from_chars(first, last, value, base);
}

template <class T>
enable_if_t<is_floating_point<T>::value, from_chars_result>
from_chars_of_integers(const char *first, const char *last, T &value,
                       chars_format format = chars_format::general) = delete;

} // namespace std

#define from_chars from_chars_of_integers

#endif // TADAH_TESTS_INTEGER_FROM_CHARS_H
