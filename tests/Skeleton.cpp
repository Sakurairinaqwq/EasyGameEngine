#include <EGE/Animation.h>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace EGE;
using EGEFramework::F3DSkeleton;
namespace {
int checks=0;
#define CHECK(x) do { ++checks; if(!(x)) throw std::runtime_error("line "+std::to_string(__LINE__)+" " #x); } while(false)
template<class F> void rejects(F f) {
    try {f();} catch(const std::exception&) {CHECK(true);return;}
    CHECK(false);
}
bool near(float a,float b) {return std::abs(a-b)<1e-4f;}
void parse(XMLFile& doc,const char* xml) {
    if(doc.Parse(xml)!=tinyxml2::XML_SUCCESS) throw std::runtime_error(doc.ErrorStr());
}
void explicitPalette() {
    XMLFile rig,clip;
    parse(rig,R"(<Root><skeleton name="rig" number="2">
        <bone name="Root" id="7" tx="10" rz="0.70710678" rw="0.70710678" ot="0">
            <bone name="joint B" id="2" tx="2" ot="1"
                  orx="0" ory="0" orz="0.70710678" orw="0.70710678" otx="1" oty="0" otz="0">
                <bone name="socket" id="9" ty="3" ot="0"/>
            </bone>
            <bone name="joint A" id="1" ot="1"
                  orx="0" ory="0" orz="0" orw="1" otx="0" oty="0" otz="0"/>
        </bone>
    </skeleton></Root>)");
    parse(clip,R"(<root><sklani name="motion" fps="30" duration="100" mode="repeat">
        <track name="joint B"><key time="0" tx="2"/></track>
        <track name="Root" direction="forward" mode="once">
            <key time="0" tx="10" rz="0.70710678" rw="0.70710678"/>
            <key time="66.66667" tx="14" rz="-0.70710678" rw="-0.70710678"/>
        </track>
    </sklani></root>)");
    auto tracks=F3DSkeleton::LoadAnimation(clip);
    CHECK(tracks.size()==2 && tracks.at("Root").size()==2);
    CHECK(tracks.at("Root")[1].time==66 && tracks.at("Root")[0].pose.rotation.z<0);
    auto skeleton=F3DSkeleton::Load(rig,&clip);
    CHECK(skeleton.bones.size()==4 && skeleton.bones[2].name=="socket");
    CHECK(skeleton.bones[2].parent==1 && skeleton.bones[2].id==9);
    CHECK(skeleton.bones[0].keys.size()==2 && skeleton.bones[2].keys.empty());
    CHECK(near(F3DSkeleton::Load(rig).World(0)[1].m[3][1],-2));
    auto world=skeleton.World(33);
    CHECK(world.size()==4 && near(world[2].m[3][0],15) && near(world[2].m[3][1],-2));
    auto palette=skeleton.Sample(33);
    CHECK(palette.size()==3 && palette[0]==Matrix4::cIdentity);
    CHECK(near(palette[2].m[3][0],12) && near(palette[2].m[3][1],-3));
    CHECK(near(palette[2].m[0][0],1) && near(palette[1].m[0][1],-1));
    CHECK(near(skeleton.World(-1)[0].m[3][0],10) && near(skeleton.World(100)[0].m[3][0],14));

    GeometryMeshChunk mesh;
    mesh.vertexType|=GeometryMeshChunk::Skin|GeometryMeshChunk::Normal|GeometryMeshChunk::Tangent;
    mesh.vertices={{1,0,0},{1,0,0},{5,6,7}};
    auto& first=mesh.vertices[0];
    first.bones={1,255,255,255}; first.weights[0]=1; first.nx=1; first.ty=1;
    mesh.vertices[1].bones={1,2,0,0}; mesh.vertices[1].weights={1,3,0,0};
    auto result=skeleton.Skin(mesh,33);
    const auto& v=result.vertices[0];
    CHECK(near(v.x,12) && near(v.y,-1) && near(v.ny,-1) && near(v.tx,1));
    CHECK(near(result.vertices[1].x,12.75f) && near(result.vertices[1].y,-2.5f));
    CHECK(result.vertices[2].x==5 && first.x==1);
    first.bones[0]=9;
    rejects([&]{skeleton.Skin(mesh,0);});
    first.weights[0]=std::numeric_limits<float>::quiet_NaN();
    rejects([&]{skeleton.Skin(mesh,0);});
}
void implicitPalette() {
    XMLFile rig,clip;
    parse(rig,"<root><skeleton><bone name='base' id='12' tx='4'><bone name='tip' id='1' tx='3'/></bone></skeleton></root>");
    parse(clip,"<Root><sklani><track name='tip'><key time='10' tx='3'/><key time='30' tx='7'/></track></sklani></Root>");
    auto skeleton=F3DSkeleton::Load(rig,&clip);
    CHECK(skeleton.Sample(0).size()==3 && near(skeleton.Sample(0)[2].m[3][0],0));
    CHECK(near(skeleton.World(20)[1].m[3][0],9) && near(skeleton.Sample(20)[2].m[3][0],2));
    parse(clip,"<sklani name='static' duration='200'/>");
    CHECK(F3DSkeleton::LoadAnimation(clip).empty());
    CHECK(near(F3DSkeleton::Load(rig,&clip).World(90)[1].m[3][0],7));
    parse(rig,"<F3DSkeleton number='1'><bone name='base' id='0' ty='5' rz='1' rw='1'/></F3DSkeleton>");
    parse(clip,"<F3DSkeletonAni><track name='base'><key time='0'/><key time='1.5' tx='4'/></track></F3DSkeletonAni>");
    skeleton=F3DSkeleton::Load(rig,&clip);
    CHECK(near(skeleton.World(.75f)[0].m[0][1],1) && near(skeleton.World(.75f)[0].m[3][1],5));
    CHECK(skeleton.Sample(.75f).size()==1 && near(skeleton.Sample(.75f)[0].m[3][0],2));
    F3DSkeleton manual;
    manual.bones.resize(2); manual.bones[1].parent=0;
    manual.bones[0].keys={{0,{}},{2,{{4,0,0}}}};
    CHECK(near(manual.Sample(1)[1].m[3][0],2));
    manual.bones[0].parent=1;
    rejects([&]{manual.World(0);});
    rejects([&]{skeleton.Sample(std::numeric_limits<float>::infinity());});
}
void rotationAndScale() {
    XMLFile rig,clip;
    auto bytes=BinaryXMLFile::Encode(R"(<Root><skeleton number="2">
        <bone id="1" name="pivot" ot="false" tx="1">
            <bone id="2" name="point" tx="2" ot="true"
                  orx="0" ory="0" orz="0" orw="1" otx="-3" oty="0" otz="0"/>
        </bone></skeleton></Root>)");
    parse(rig,BinaryXMLFile::Decode(bytes).c_str());
    parse(clip,"<sklani><track name='pivot'><key time='0' rw='0'/><key time='40' rz='1' rw='0'/></track></sklani>");
    auto skeleton=F3DSkeleton::Load(rig,&clip);
    CHECK(near(skeleton.Sample(0)[1].m[3][0],1) && near(skeleton.Sample(0)[2].m[3][0],0));
    auto point=skeleton.World(20)[1].GetTranslationVector();
    CHECK(near(point.x,1) && near(point.y,-2));
    parse(clip,"<sklani><track name='pivot'><key time='0'/><key time='40' sx='3'/></track></sklani>");
    skeleton=F3DSkeleton::Load(rig,&clip);
    GeometryMeshChunk mesh;
    mesh.vertexType|=GeometryMeshChunk::Normal|GeometryMeshChunk::Tangent;
    auto& v=mesh.vertices.emplace_back();
    v.x=1; v.nx=1; v.ny=1; v.tx=1; v.ty=-1; v.bones[0]=1; v.weights[0]=1;
    auto scaled=skeleton.Skin(mesh,20).vertices.front();
    CHECK(near(scaled.x,3) && near(scaled.ny,2*scaled.nx) && near(scaled.tx,-2*scaled.ty));
}
void malformed() {
    XMLFile rig,clip;
    for(auto* xml:{"<skeleton/>","<skeleton><bone name='a' id='2'><bone name='b' id='2'/></bone></skeleton>",
                   "<skeleton><bone name='a'/><bone name='a'/></skeleton>","<skeleton><bone name='a' tx='nan'/></skeleton>",
                   "<skeleton number='1'><bone name='a' ot='1'/></skeleton>","<skeleton number='-2'/>",
                   "<F3DSkeleton number='2'><bone name='a'/></F3DSkeleton>"}) {
        parse(rig,xml); rejects([&]{F3DSkeleton::Load(rig);});
    }
    for(auto* xml:{"<root/>","<sklani><track/></sklani>","<sklani><track name='a'/></sklani>",
                   "<sklani><track name='a'><key/></track></sklani>","<sklani><track name='a'><key time='3ms'/></track></sklani>",
                   "<sklani><track name='a'><key time='1'/><key time='1.9'/></track></sklani>",
                   "<sklani><track name='a'><key time='0'/></track><track name='a'><key time='1'/></track></sklani>"}) {
        parse(clip,xml); rejects([&]{F3DSkeleton::LoadAnimation(clip);});
    }
    parse(rig,"<skeleton><bone name='Base'/></skeleton>");
    parse(clip,"<sklani><track name='base'><key time='0'/></track></sklani>");
    rejects([&]{F3DSkeleton::Load(rig,&clip);});
}
}
int main() {
    try {
        explicitPalette(); implicitPalette(); rotationAndScale(); malformed();
        std::cout<<"Skeleton checks passed "<<checks<<'\n';
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
