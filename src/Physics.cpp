#include <EGE/Services.h>
#include <algorithm>
#include <stdexcept>

namespace EGE {
namespace {
using Body=PhysxRigidBody;
using Shape=Body::Shape;
// Return a separation normal from a towards b and a positive penetration depth.
float boxOverlap(Vector3 delta,Vector3 ext,Vector3& normal) {
    auto overlap=ext-Vector3(std::abs(delta.x),std::abs(delta.y),std::abs(delta.z));
    if (overlap.x<=overlap.y && overlap.x<=overlap.z) {
        normal={std::copysign(1.f,delta.x),0,0}; return overlap.x;
    }
    if (overlap.y<=overlap.z) {normal={0,std::copysign(1.f,delta.y),0}; return overlap.y;}
    normal={0,0,std::copysign(1.f,delta.z)}; return overlap.z;
}
float collision(const Body& a,const Body& b,Vector3& n) {
    auto delta=b.center-a.center;
    if (a.shape==Shape::Box && b.shape==Shape::Box) return boxOverlap(delta,a.halfSize+b.halfSize,n);
    if (a.shape==Shape::Sphere && b.shape==Shape::Sphere) {
        float d=delta.Magnitude(); n=d>0?delta/d:Vector3(1,0,0); return a.radius+b.radius-d;
    }
    if (a.shape==Shape::Sphere) { float depth=collision(b,a,n); n=-n; return depth; }
    const auto h=a.halfSize;
    auto diff=delta-Vector3(std::clamp(delta.x,-h.x,h.x),std::clamp(delta.y,-h.y,h.y),std::clamp(delta.z,-h.z,h.z));
    float d=diff.Magnitude();
    if(d>0) {n=diff/d;return b.radius-d;}
    return b.radius+boxOverlap(delta,h,n);
}
}
PhysxScene::ID PhysxScene::AddBody(const PhysxRigidBody& body) {
    if (!(body.inverseMass>=0 && body.radius>0 && body.halfSize.x>0 && body.halfSize.y>0 && body.halfSize.z>0 &&
          body.damping>=0 && body.restitution>=0 && body.restitution<=1)) throw std::invalid_argument("invalid body");
    if (!next_) throw std::overflow_error("body ID limit");
    bodies_.emplace(next_,body);
    return next_++;
}
void PhysxScene::Tick(std::int32_t ms,std::uint32_t) {
    substeps_+=std::clamp(ms,0,250)*120;
    while(substeps_>=1000) { Step(1.f/120.f); substeps_-=1000; }
}
void PhysxScene::Step(float dt) {
    if (!(dt>=0 && std::isfinite(dt))) throw std::invalid_argument("invalid time step");
    contacts_.clear();
    for(auto& [id,body]:bodies_) if (body.inverseMass>0) {
        body.velocity=(body.velocity+gravity*dt)/(1+body.damping*dt);
        body.center+=body.velocity*dt;
    }
    for(auto i=bodies_.begin();i!=bodies_.end();++i) for(auto j=std::next(i);j!=bodies_.end();++j) {
        auto& a=i->second; auto& b=j->second;
        float inv=a.inverseMass+b.inverseMass;
        if(inv==0) continue;
        Vector3 normal;
        float penetration=collision(a,b,normal);
        if(penetration<=0) continue;
        contacts_.emplace_back(i->first,j->first);
        a.center-=normal*(penetration*a.inverseMass/inv);
        b.center+=normal*(penetration*b.inverseMass/inv);
        float relative=Vector3::Dot(b.velocity-a.velocity,normal);
        if (relative<0) {
            auto impulse=normal*(-(1+std::min(a.restitution,b.restitution))*relative/inv);
            a.ApplyCentralImpulse(-impulse); b.ApplyCentralImpulse(impulse);
        }
    }
}
}
