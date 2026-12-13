// PW static OBJ round trip. GPL-3.0-or-later.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <istream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <locale>
#include <set>
#include <algorithm>
namespace pw {
struct ObjVertex { std::array<float,3> p; std::array<float,2> uv; std::array<float,3> n; };
using ObjGroups = std::map<std::string,std::vector<ObjVertex>>;
inline std::string MaterialName(unsigned sub, unsigned primitive, uint32_t id) {
    std::ostringstream s; s << "pw_s" << sub << "_p" << primitive << "_texture_" << std::hex << id; return s.str();
}
// Blender may append .001 to a duplicated material datablock. Only normalize
// a numeric suffix on an exact expected PW material name.
inline void NormalizeMaterials(ObjGroups& groups, const std::set<std::string>& expected)
{
    ObjGroups normalized;
    for(auto& [name, vertices]:groups)
    {
        auto target=name;
        const auto dot=name.rfind('.');
        if(!expected.contains(target) && dot!=std::string::npos && dot+1<name.size() &&
            std::all_of(name.begin()+dot+1,name.end(),[](char c){return c>='0'&&c<='9';}) &&
            expected.contains(name.substr(0,dot)))
            target=name.substr(0,dot);
        auto& dest=normalized[target];
        dest.insert(dest.end(),vertices.begin(),vertices.end());
    }
    groups=std::move(normalized);
}
// Ear clipping on the dominant projection of the face. Preserve the input
// winding and the independent per-corner UV/normal indices.
inline std::vector<ObjVertex> TriangulateFace(const std::vector<ObjVertex>& face)
{
    if(face.size()<3) throw std::runtime_error("Invalid OBJ face");
    if(face.size()==3) return face;
    std::array<double,3> normal{};
    for(size_t i=0;i<face.size();++i)
    {
        const auto& a=face[i].p;const auto& b=face[(i+1)%face.size()].p;
        for(unsigned k=0;k<3;++k) normal[k]+=(double(a[(k+1)%3])-b[(k+1)%3])*(double(a[(k+2)%3])+b[(k+2)%3]);
    }
    unsigned axis=0;
    for(unsigned k=1;k<3;++k) if(std::abs(normal[k])>std::abs(normal[axis])) axis=k;
    if(std::abs(normal[axis])<1e-12) throw std::runtime_error("Degenerate OBJ polygon");
    const double sign=normal[axis]>0?1:-1;
    const unsigned x=(axis+1)%3,y=(axis+2)%3;
    auto cross=[&](size_t a,size_t b,size_t c){
        return ((double(face[b].p[x])-face[a].p[x])*(double(face[c].p[y])-face[a].p[y])-
                (double(face[b].p[y])-face[a].p[y])*(double(face[c].p[x])-face[a].p[x]))*sign;
    };
    std::vector<size_t> ring;for(size_t i=0;i<face.size();++i)ring.push_back(i);
    std::vector<ObjVertex> out;
    while(ring.size()>3)
    {
        bool clipped=false;
        for(size_t i=0;i<ring.size();++i)
        {
            const auto a=ring[(i+ring.size()-1)%ring.size()],b=ring[i],c=ring[(i+1)%ring.size()];
            if(cross(a,b,c)<=1e-12) continue;
            bool inside=false;
            for(auto p:ring) if(p!=a&&p!=b&&p!=c&&cross(a,b,p)>=-1e-12&&cross(b,c,p)>=-1e-12&&cross(c,a,p)>=-1e-12){inside=true;break;}
            if(inside) continue;
            out.insert(out.end(),{face[a],face[b],face[c]});
            ring.erase(ring.begin()+i);clipped=true;break;
        }
        if(!clipped) throw std::runtime_error("Cannot triangulate OBJ polygon; triangulate in Blender");
    }
    out.insert(out.end(),{face[ring[0]],face[ring[1]],face[ring[2]]});
    return out;
}
inline ObjGroups ReadOBJ(std::istream& input) {
    std::vector<std::array<float,3>> pos,norm;
    std::vector<std::array<float,2>> uv;
    ObjGroups result;
    std::string line, material;
    size_t corners=0;
    auto index=[](const std::string& str,size_t count) -> size_t {
        size_t used=0; const auto n=std::stoll(str,&used);
        if(used!=str.size() || !n || n>static_cast<long long>(count) || n< -static_cast<long long>(count)) throw std::runtime_error("Invalid OBJ index");
        return n>0 ? size_t(n-1) : size_t(static_cast<long long>(count)+n);
    };
    auto vec=[](auto& dst,std::istringstream& s) {
        for(auto& f:dst) if(!(s>>f) || !std::isfinite(f) || std::abs(f)>1000000.0f) throw std::runtime_error("Invalid OBJ coordinate");
    };
    while(std::getline(input,line)) {
        if(line.size()>65536) throw std::runtime_error("OBJ line exceeds limit");
        std::istringstream s(line); s.imbue(std::locale::classic());
        std::string tag; s>>tag;
        if(tag=="v") { std::array<float,3> a{}; vec(a,s); pos.push_back(a); }
        else if(tag=="vt") { std::array<float,2> a{}; vec(a,s); uv.push_back(a); }
        else if(tag=="vn") { std::array<float,3> a{}; vec(a,s); norm.push_back(a); }
        else if(tag=="usemtl") { s>>material; if(material.empty()) throw std::runtime_error("Missing OBJ material"); }
        else if(tag=="f") {
            if(material.empty()) throw std::runtime_error("Faces must retain exported PW material names");
            std::vector<ObjVertex> face; std::string token;
            while(s>>token) {
                if(token.starts_with("#")) break;
                const auto a=token.find('/'), b= a==std::string::npos ? a : token.find('/',a+1);
                if(a==std::string::npos || b==std::string::npos) throw std::runtime_error("Export OBJ with UVs and normals");
                auto vertex=ObjVertex{pos.at(index(token.substr(0,a),pos.size())),uv.at(index(token.substr(a+1,b-a-1),uv.size())),norm.at(index(token.substr(b+1),norm.size()))};
                vertex.uv[1]=1.0f-vertex.uv[1]; face.push_back(vertex);
                if(face.size()>256) throw std::runtime_error("Triangulate large polygons first");
            }
            const auto triangles=TriangulateFace(face);
            if(corners+triangles.size()>1000000) throw std::runtime_error("OBJ exceeds triangle budget");
            auto& group=result[material]; group.insert(group.end(),triangles.begin(),triangles.end()); corners+=triangles.size();
        }
        if(pos.size()>1000000 || uv.size()>1000000 || norm.size()>1000000) throw std::runtime_error("OBJ exceeds vertex budget");
    }
    if(result.empty()) throw std::runtime_error("OBJ has no faces");
    return result;
}
}
