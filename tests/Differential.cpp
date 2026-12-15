#include <EGE/Animation.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>

using namespace EGE;
using namespace EGEFramework;
namespace {
void read(std::istream& in,Vector2& v){in>>v.x>>v.y;}
void read(std::istream& in,Vector3& v){in>>v.x>>v.y>>v.z;}
void read(std::istream& in,Quaternion& v){in>>v.x>>v.y>>v.z>>v.w;}
template<class Matrix> void read(std::istream& in,Matrix& a){for(auto& row:a.m) for(float& f:row) in>>f;}
std::vector<float> values(Vector2 v){return {v.x,v.y};}
std::vector<float> values(Vector3 v){return {v.x,v.y,v.z};}
std::vector<float> values(Quaternion q){return {q.x,q.y,q.z,q.w};}
template<class Matrix> std::vector<float> values(const Matrix& a){
    std::vector<float> out;
    for(auto& row:a.m) for(float f:row) out.push_back(f);
    return out;
}
template<class A,class B> std::vector<float> multiply(std::istream& in) {
    A a; B b; read(in,a); read(in,b); a*=b; return values(a);
}
std::vector<float> run(std::string op,std::istream& in) {
    if(op=="v2m3") return multiply<Vector2,Matrix3>(in);
    if(op=="v3m3") return multiply<Vector3,Matrix3>(in);
    if(op=="v3m4") return multiply<Vector3,Matrix4>(in);
    if(op=="m3m3") return multiply<Matrix3,Matrix3>(in);
    if(op=="m4m4") return multiply<Matrix4,Matrix4>(in);
    if(op=="quat") return multiply<Quaternion,Quaternion>(in);
    float t=0; in>>t;
    if(op.starts_with("Integral")) return {FInterpolator::Find(op.substr(8)).GetIntegral()};
    return {FInterpolator::Find(op).Calculate(t)};
}
}
int main(int argc,char** argv) try {
    if(argc!=2) throw std::invalid_argument("reference file missing");
    std::ifstream data(argv[1]);
    std::string line,op;
    std::set<std::string> functions;
    unsigned rows=0,errors=0;
    float worst=0;
    while(std::getline(data,line)) {
        ++rows;
        std::istringstream in(line);
        in>>op;
        functions.insert(op);
        for(float v:run(op,in)) {
            float expected;
            if(!(in>>expected)) throw std::runtime_error("truncated reference row");
            auto difference=std::abs(expected-v);
            worst=std::max(worst,difference);
            if(!std::isfinite(v) || difference>2e-5f*std::max(1.f,std::abs(expected))) {
                if(++errors<16) std::cerr<<op<<" row "<<rows<<": ARM="<<expected<<" desktop="<<v<<'\n';
            }
        }
        std::string extra;
        if(in>>extra) throw std::runtime_error("extra values in row");
    }
    std::cout<<rows<<" cases, "<<functions.size()<<" functions, "<<errors<<" differences over tolerance; max abs="<<worst<<'\n';
    return errors || rows!=688 || functions.size()!=94;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
