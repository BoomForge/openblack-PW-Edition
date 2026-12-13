#include "Resources/PWObjImport.h"
#include <cassert>
int main() {
    auto mat=pw::MaterialName(2,0,42);
    std::istringstream s("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl "+mat+"\nf 1/1/1 2/2/1 3/3/1\n");
    auto groups=pw::ReadOBJ(s); assert(groups.at(mat).size()==3);assert(groups.at(mat)[0].uv[1]==1);
    // Position and texture indices are independent, including UV seams on a shared position.
    std::istringstream edited("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0.125 0.25\nvt 0.75 0.5\nvt 0.375 0.875\nvt 0.625 0.125\nvn 0 0 1\nusemtl "+mat+"\nf 1/3/1 2/1/1 3/2/1\nf 1/4/1 3/2/1 2/1/1\n");
    const auto verts=pw::ReadOBJ(edited).at(mat);
    assert(verts.size()==6 && verts[0].uv[0]==0.375f && verts[0].uv[1]==0.125f);
    assert(verts[0].p==verts[3].p && verts[3].uv[0]==0.625f && verts[3].uv[1]==0.875f);
    std::istringstream quad("v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nvn 0 0 1\nusemtl "+mat+".001\nf 1/1/1 2/2/1 3/3/1 4/4/1\n");
    auto q=pw::ReadOBJ(quad);pw::NormalizeMaterials(q,{mat});assert(q.size()==1&&q.at(mat).size()==6);
    std::istringstream bad("v 0 0 0\nusemtl x\nf 1 2 3\n");bool rejected=false;try{pw::ReadOBJ(bad);}catch(const std::exception&){rejected=true;}assert(rejected);
}
