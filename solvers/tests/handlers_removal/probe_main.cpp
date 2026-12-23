// SPDX-License-Identifier: LGPL-2.1-or-later
// The probe of check_handlers_removal.cmake (CTest
// solvers_nfptarget_handlers_removal): it takes the address of each table of
// handlers of nfptarget_handlers_gen.h, so the program links only when a
// handler is defined for each key, line option and form the header
// declares.
#include <tadah/solvers/nfptarget_handlers_gen.h>

int main()
{
    namespace R = tadah::solvers::nfptarget_registry;
    const void* volatile keys = &R::kKeyHandlers;
    const void* volatile options = &R::kOptionHandlers;
    const void* volatile forms = &R::kFormHandlers;
    return keys != nullptr && options != nullptr && forms != nullptr ? 0 : 1;
}
