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
namespace pw {
struct ObjVertex { std::array<float,3> p; std::array<float,2> uv; std::array<float,3> n; };
using ObjGroups = std::map<std::string,std::vector<ObjVertex>>;
inline std::string MaterialName(unsigned sub, unsigned primitive, uint32_t id) {
    std::ostringstream s; s << "pw_s" << sub << "_p" << primitive << "_texture_" << std::hex << id; return s.str();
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
            if(face.size()<3) throw std::runtime_error("Invalid OBJ face");
            if(face.size()!=3) throw std::runtime_error("Triangulate faces when exporting from Blender");
            if(corners+3>1000000) throw std::runtime_error("OBJ exceeds triangle budget");
            auto& group=result[material]; group.insert(group.end(),face.begin(),face.end()); corners+=3;
        }
        if(pos.size()>1000000 || uv.size()>1000000 || norm.size()>1000000) throw std::runtime_error("OBJ exceeds vertex budget");
    }
    if(result.empty()) throw std::runtime_error("OBJ has no faces");
    return result;
}
}
