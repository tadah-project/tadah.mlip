// SPDX-License-Identifier: LGPL-2.1-or-later
#include "tadah/models/descriptors/d2/d2_all.h"
namespace tadah {

// At the scope of tadah: a specialisation of a member of core::Registry may
// be defined only in a namespace that encloses core.
template<>
core::Registry<models::D_Base>::Map& core::Registry<models::D_Base>::registry =
  core::Registry<models::D_Base>::instance();
template<>
core::Registry<models::D_Base,core::Context&>::Map& core::Registry<models::D_Base,core::Context&>::registry =
  core::Registry<models::D_Base,core::Context&>::instance();
template<>
core::Registry<models::D_Base,const core::Context&>::Map& core::Registry<models::D_Base,const core::Context&>::registry =
  core::Registry<models::D_Base,const core::Context&>::instance();
template<>
core::Registry<models::D2_Base,core::Context&>::Map& core::Registry<models::D2_Base,core::Context&>::registry =
  core::Registry<models::D2_Base,core::Context&>::instance();
template<>
core::Registry<models::D2_Base,const core::Context&>::Map& core::Registry<models::D2_Base,const core::Context&>::registry =
  core::Registry<models::D2_Base,const core::Context&>::instance();

namespace models {

tadah::core::Registry<D_Base>::Register<D2_Blip> D2_Blip_0( "D2_Blip" );
tadah::core::Registry<D_Base>::Register<D2_Knot5> D2_Knot5_0( "D2_Knot5" );
tadah::core::Registry<D_Base>::Register<D2_Blip5> D2_Blip5_0( "D2_Blip5" );
tadah::core::Registry<D_Base>::Register<D2_Poly4> D2_Poly4_0( "D2_Poly4" );
tadah::core::Registry<D_Base>::Register<D2_Bessel> D2_Bessel_0( "D2_Bessel" );
tadah::core::Registry<D_Base>::Register<D2_BP> D2_BP_0( "D2_BP" );
tadah::core::Registry<D_Base>::Register<D2_Dummy> D2_Dummy_0( "D2_Dummy" );
tadah::core::Registry<D_Base>::Register<D2_EAM> D2_EAM_0( "D2_EAM" );
tadah::core::Registry<D_Base>::Register<D2_LJ> D2_LJ_0( "D2_LJ" );
tadah::core::Registry<D_Base>::Register<D2_MIE> D2_MIE_0( "D2_MIE" );
tadah::core::Registry<D_Base>::Register<D2_ZBL> D2_ZBL_0( "D2_ZBL" );
tadah::core::Registry<D_Base>::Register<D2_mJoin> D2_mJoin_0( "D2_mJoin" );

tadah::core::Registry<D_Base,tadah::core::Context&>::Register<D2_Blip> D2_Blip_00( "D2_Blip" );
tadah::core::Registry<D_Base,tadah::core::Context&>::Register<D2_Knot5> D2_Knot5_00( "D2_Knot5" );
tadah::core::Registry<D_Base,tadah::core::Context&>::Register<D2_Blip5> D2_Blip5_00( "D2_Blip5" );
tadah::core::Registry<D_Base,tadah::core::Context&>::Register<D2_Poly4> D2_Poly4_00( "D2_Poly4" );
tadah::core::Registry<D_Base,tadah::core::Context&>::Register<D2_Bessel> D2_Bessel_00( "D2_Bessel" );
tadah::core::Registry<D_Base,tadah::core::Context&>::Register<D2_BP> D2_BP_00( "D2_BP" );
tadah::core::Registry<D_Base,tadah::core::Context&>::Register<D2_Dummy> D2_Dummy_00( "D2_Dummy" );
tadah::core::Registry<D_Base,tadah::core::Context&>::Register<D2_EAM> D2_EAM_00( "D2_EAM" );
tadah::core::Registry<D_Base,tadah::core::Context&>::Register<D2_LJ> D2_LJ_00( "D2_LJ" );
tadah::core::Registry<D_Base,tadah::core::Context&>::Register<D2_MIE> D2_MIE_00( "D2_MIE" );
tadah::core::Registry<D_Base,tadah::core::Context&>::Register<D2_ZBL> D2_ZBL_00( "D2_ZBL" );
tadah::core::Registry<D_Base,tadah::core::Context&>::Register<D2_mJoin> D2_mJoin_00( "D2_mJoin" );

tadah::core::Registry<D_Base,const tadah::core::Context&>::Register<D2_Blip> cD2_Blip_00( "D2_Blip" );
tadah::core::Registry<D_Base,const tadah::core::Context&>::Register<D2_Knot5> cD2_Knot5_00( "D2_Knot5" );
tadah::core::Registry<D_Base,const tadah::core::Context&>::Register<D2_Blip5> cD2_Blip5_00( "D2_Blip5" );
tadah::core::Registry<D_Base,const tadah::core::Context&>::Register<D2_Poly4> cD2_Poly4_00( "D2_Poly4" );
tadah::core::Registry<D_Base,const tadah::core::Context&>::Register<D2_Bessel> cD2_Bessel_00( "D2_Bessel" );
tadah::core::Registry<D_Base,const tadah::core::Context&>::Register<D2_BP> cD2_BP_00( "D2_BP" );
tadah::core::Registry<D_Base,const tadah::core::Context&>::Register<D2_Dummy> cD2_Dummy_00( "D2_Dummy" );
tadah::core::Registry<D_Base,const tadah::core::Context&>::Register<D2_EAM> cD2_EAM_00( "D2_EAM" );
tadah::core::Registry<D_Base,const tadah::core::Context&>::Register<D2_LJ> cD2_LJ_00( "D2_LJ" );
tadah::core::Registry<D_Base,const tadah::core::Context&>::Register<D2_MIE> cD2_MIE_00( "D2_MIE" );
tadah::core::Registry<D_Base,const tadah::core::Context&>::Register<D2_ZBL> cD2_ZBL_00( "D2_ZBL" );
tadah::core::Registry<D_Base,const tadah::core::Context&>::Register<D2_mJoin> cD2_mJoin_00( "D2_mJoin" );

tadah::core::Registry<D2_Base,tadah::core::Context&>::Register<D2_Blip> D2_Blip_1( "D2_Blip" );
tadah::core::Registry<D2_Base,tadah::core::Context&>::Register<D2_Knot5> D2_Knot5_1( "D2_Knot5" );
tadah::core::Registry<D2_Base,tadah::core::Context&>::Register<D2_Blip5> D2_Blip5_1( "D2_Blip5" );
tadah::core::Registry<D2_Base,tadah::core::Context&>::Register<D2_Poly4> D2_Poly4_1( "D2_Poly4" );
tadah::core::Registry<D2_Base,tadah::core::Context&>::Register<D2_Bessel> D2_Bessel_1( "D2_Bessel" );
tadah::core::Registry<D2_Base,tadah::core::Context&>::Register<D2_BP> D2_BP_1( "D2_BP" );
tadah::core::Registry<D2_Base,tadah::core::Context&>::Register<D2_Dummy> D2_Dummy_1( "D2_Dummy" );
tadah::core::Registry<D2_Base,tadah::core::Context&>::Register<D2_EAM> D2_EAM_1( "D2_EAM" );
tadah::core::Registry<D2_Base,tadah::core::Context&>::Register<D2_LJ> D2_LJ_1( "D2_LJ" );
tadah::core::Registry<D2_Base,tadah::core::Context&>::Register<D2_MIE> D2_MIE_1( "D2_MIE" );
tadah::core::Registry<D2_Base,tadah::core::Context&>::Register<D2_ZBL> D2_ZBL_1( "D2_ZBL" );
tadah::core::Registry<D2_Base,tadah::core::Context&>::Register<D2_mJoin> D2_mJoin_1( "D2_mJoin" );

tadah::core::Registry<D2_Base,const tadah::core::Context&>::Register<D2_Blip> cD2_Blip_1( "D2_Blip" );
tadah::core::Registry<D2_Base,const tadah::core::Context&>::Register<D2_Knot5> cD2_Knot5_1( "D2_Knot5" );
tadah::core::Registry<D2_Base,const tadah::core::Context&>::Register<D2_Blip5> cD2_Blip5_1( "D2_Blip5" );
tadah::core::Registry<D2_Base,const tadah::core::Context&>::Register<D2_Poly4> cD2_Poly4_1( "D2_Poly4" );
tadah::core::Registry<D2_Base,const tadah::core::Context&>::Register<D2_Bessel> cD2_Bessel_1( "D2_Bessel" );
tadah::core::Registry<D2_Base,const tadah::core::Context&>::Register<D2_BP> cD2_BP_1( "D2_BP" );
tadah::core::Registry<D2_Base,const tadah::core::Context&>::Register<D2_Dummy> cD2_Dummy_1( "D2_Dummy" );
tadah::core::Registry<D2_Base,const tadah::core::Context&>::Register<D2_EAM> cD2_EAM_1( "D2_EAM" );
tadah::core::Registry<D2_Base,const tadah::core::Context&>::Register<D2_LJ> cD2_LJ_1( "D2_LJ" );
tadah::core::Registry<D2_Base,const tadah::core::Context&>::Register<D2_MIE> cD2_MIE_1( "D2_MIE" );
tadah::core::Registry<D2_Base,const tadah::core::Context&>::Register<D2_ZBL> cD2_ZBL_1( "D2_ZBL" );
tadah::core::Registry<D2_Base,const tadah::core::Context&>::Register<D2_mJoin> cD2_mJoin_1( "D2_mJoin" );

} // namespace models
} // namespace tadah
