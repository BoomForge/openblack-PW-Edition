#include "Resources/PWObjImport.h"
#include <cassert>
int main() {
    auto mat=pw::MaterialName(2,0,42);
    std::istringstream s("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl "+mat+"\nf 1/1/1 2/2/1 3/3/1\n");
    auto groups=pw::ReadOBJ(s); assert(groups.at(mat).size()==3);assert(groups.at(mat)[0].uv[1]==1);
    std::istringstream bad("v 0 0 0\nusemtl x\nf 1 2 3\n");bool rejected=false;try{pw::ReadOBJ(bad);}catch(const std::exception&){rejected=true;}assert(rejected);
}
