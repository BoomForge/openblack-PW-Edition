#include "Resources/PWTerrainTiling.h"
#include <cassert>
#include <chrono>
int main()
{
    assert(pw::EffectiveTerrainRepeats(0,8)==8);
    assert(pw::EffectiveTerrainRepeats(4,8)==4);
    assert(pw::EffectiveTerrainRepeats(-1,8)==1&&pw::EffectiveTerrainRepeats(-2,8)==1);
    assert(!pw::ValidTerrainTiling(-3)&&!pw::ValidTerrainTiling(17));
    auto dir=std::filesystem::temp_directory_path()/("pw-tiling-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto path=dir/"layer-tiling.cfg";
    pw::TerrainTiling a{},b{};a[1]=4.5f;a[2]=-1;a[255]=-2;
    std::string error;
    assert(pw::SaveTerrainTiling(path,a,error)&&pw::LoadTerrainTiling(path,b,error)&&a==b);
    {std::ofstream out(path);out<<"PW_TERRAIN_TILING_1\n256 4\n";}
    assert(!pw::LoadTerrainTiling(path,b,error)&&a==b);
    assert(pw::LoadTerrainTiling(dir/"missing.cfg",b,error)&&b==pw::TerrainTiling{});
    std::filesystem::remove_all(dir);
}
