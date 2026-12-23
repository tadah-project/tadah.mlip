// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/functions/f_all.h>
#include <tadah/core/registry.h>
namespace tadah {

// At the scope of tadah: a specialisation of a member of core::Registry may
// be defined only in a namespace that encloses core.
template<>
core::Registry<models::Function_Base>::Map& core::Registry<models::Function_Base>::registry =
  core::Registry<models::Function_Base>::instance();
template<>
core::Registry<models::Function_Base,core::Context&>::Map& core::Registry<models::Function_Base,core::Context&>::registry =
  core::Registry<models::Function_Base,core::Context&>::instance();

namespace models {

tadah::core::Registry<Function_Base>::Register<BF_Linear> BF_Linear_1( "BF_Linear" );
tadah::core::Registry<Function_Base,tadah::core::Context&>::Register<BF_Linear> BF_Linear_2( "BF_Linear" );
tadah::core::Registry<Function_Base>::Register<BF_Polynomial2> BF_Polynomial2_1( "BF_Polynomial2" );
tadah::core::Registry<Function_Base,tadah::core::Context&>::Register<BF_Polynomial2> BF_Polynomial2_2( "BF_Polynomial2" );
tadah::core::Registry<Function_Base>::Register<BF_Expand> BF_Expand_1( "BF_Expand" );
tadah::core::Registry<Function_Base,tadah::core::Context&>::Register<BF_Expand> BF_Expand_2( "BF_Expand" );
tadah::core::Registry<Function_Base>::Register<Kern_Linear> Kern_Linear_1( "Kern_Linear" );
tadah::core::Registry<Function_Base,tadah::core::Context&>::Register<Kern_Linear> Kern_Linear_2( "Kern_Linear" );
tadah::core::Registry<Function_Base>::Register<Kern_LQ> Kern_LQ_1( "Kern_LQ" );
tadah::core::Registry<Function_Base,tadah::core::Context&>::Register<Kern_LQ> Kern_LQ_2( "Kern_LQ" );
tadah::core::Registry<Function_Base>::Register<Kern_Polynomial> Kern_Polynomial_1( "Kern_Polynomial" );
tadah::core::Registry<Function_Base,tadah::core::Context&>::Register<Kern_Polynomial> Kern_Polynomial_2( "Kern_Polynomial" );
tadah::core::Registry<Function_Base>::Register<Kern_Quadratic> Kern_Quadratic_1( "Kern_Quadratic" );
tadah::core::Registry<Function_Base,tadah::core::Context&>::Register<Kern_Quadratic> Kern_Quadratic_2( "Kern_Quadratic" );
tadah::core::Registry<Function_Base>::Register<Kern_RBF> Kern_RBF_1( "Kern_RBF" );
tadah::core::Registry<Function_Base,tadah::core::Context&>::Register<Kern_RBF> Kern_RBF_2( "Kern_RBF" );
tadah::core::Registry<Function_Base>::Register<Kern_Sigmoid> Kern_Sigmoid_1( "Kern_Sigmoid" );
tadah::core::Registry<Function_Base,tadah::core::Context&>::Register<Kern_Sigmoid> Kern_Sigmoid_2( "Kern_Sigmoid" );


} // namespace models
} // namespace tadah
