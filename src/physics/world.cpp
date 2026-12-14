#include "world.h"
#include <cmath>
#include <cfloat>

namespace tag {

void CollisionWorld::clear(){ cols_.clear(); }

int CollisionWorld::addBox(const AABB& b, uint32_t surface, int tag){
  Collider c; c.shape=Shape::Box; c.box=b; c.surface=surface; c.tag=tag;
  cols_.push_back(c); return (int)cols_.size()-1;
}

int CollisionWorld::addSlope(const AABB& footprint, Vec3 planePoint, Vec3 planeNormal, uint32_t surface, int tag){
  Collider c; c.shape=Shape::Slope; c.box=footprint; c.planePoint=planePoint;
  c.planeNormal=planeNormal.norm(); c.surface=surface; c.tag=tag;
  cols_.push_back(c); return (int)cols_.size()-1;
}

// closest point between a vertical segment and an AABB
bool CollisionWorld::segmentVsBox(const AABB& b, const Vec3& p0, const Vec3& p1, Vec3& closestOnBox, Vec3& closestOnSeg) const {
  float cx = clampf(p0.x, b.mn.x, b.mx.x);
  float cz = clampf(p0.z, b.mn.z, b.mx.z);
  float ylo = std::max(std::min(p0.y,p1.y), b.mn.y);
  float yhi = std::min(std::max(p0.y,p1.y), b.mx.y);
  float cy;
  if(ylo <= yhi) cy = (ylo+yhi)*0.5f;
  else cy = (std::max(p0.y,p1.y) < b.mn.y) ? b.mn.y : b.mx.y;
  closestOnBox = Vec3(cx,cy,cz);
  closestOnSeg = Vec3(p0.x, clampf(cy, std::min(p0.y,p1.y), std::max(p0.y,p1.y)), p0.z);
  return true;
}

float CollisionWorld::distanceTo(const Collider& c, const Vec3& p, Vec3& closestPoint) const {
  if(c.shape==Shape::Box){
    closestPoint = Vec3(clampf(p.x,c.box.mn.x,c.box.mx.x), clampf(p.y,c.box.mn.y,c.box.mx.y), clampf(p.z,c.box.mn.z,c.box.mx.z));
    return (p-closestPoint).len();
  }
  // slope: plane limited to footprint
  Vec3 q = p - c.planeNormal * (p - c.planePoint).dot(c.planeNormal);
  bool inside = q.x>=c.box.mn.x && q.x<=c.box.mx.x && q.z>=c.box.mn.z && q.z<=c.box.mx.z;
  if(inside && q.y>=c.box.mn.y-0.5f && q.y<=c.box.mx.y+0.5f){
    closestPoint = q;
    return (p-q).dot(c.planeNormal) >= 0 ? (p-q).len() : -(p-q).len();
  }
  closestPoint = Vec3(clampf(p.x,c.box.mn.x,c.box.mx.x), clampf(p.y,c.box.mn.y,c.box.mx.y), clampf(p.z,c.box.mn.z,c.box.mx.z));
  return (p-closestPoint).len();
}

static void capsuleSegment(const Vec3& pos, float radius, float height, Vec3& s0, Vec3& s1){
  float r = std::min(radius, height*0.5f);
  s0 = Vec3(pos.x, pos.y + r, pos.z);
  s1 = Vec3(pos.x, pos.y + height - r, pos.z);
}

int CollisionWorld::resolveCapsule(Vec3& pos, float radius, float height, Contact* contacts, int maxContacts) const {
  int ncontacts = 0;
  Vec3 s0,s1;
  for(int iter=0; iter<4; ++iter){
    bool any=false;
    capsuleSegment(pos, radius, height, s0, s1);
    AABB capBox;
    capBox.mn = Vec3(pos.x-radius, pos.y, pos.z-radius);
    capBox.mx = Vec3(pos.x+radius, pos.y+height, pos.z+radius);
    for(size_t i=0;i<cols_.size();++i){
      const Collider& c = cols_[i];
      // broadphase
      if(capBox.mx.x < c.box.mn.x-0.001f || capBox.mn.x > c.box.mx.x+0.001f) continue;
      if(capBox.mx.z < c.box.mn.z-0.001f || capBox.mn.z > c.box.mx.z+0.001f) continue;
      if(capBox.mx.y < c.box.mn.y-0.001f || capBox.mn.y > c.box.mx.y+0.001f) continue;

      Vec3 boxPoint, segPoint;
      if(c.shape==Shape::Box){
        segmentVsBox(c.box, s0, s1, boxPoint, segPoint);
        Vec3 d = segPoint - boxPoint;
        float dist = d.len();
        if(dist >= radius) continue;
        Vec3 nrm;
        if(dist > 1e-5f){ nrm = d / dist; }
        else {
          // deep overlap: push along the least-penetrating axis
          float dxp = capBox.mx.x - c.box.mn.x, dxn = c.box.mx.x - capBox.mn.x;
          float dzp = capBox.mx.z - c.box.mn.z, dzn = c.box.mx.z - capBox.mn.z;
          float dyp = capBox.mx.y - c.box.mn.y, dyn = c.box.mx.y - capBox.mn.y;
          float best=dxp; nrm=Vec3(1,0,0);
          if(dxn<best){best=dxn;nrm=Vec3(-1,0,0);}
          if(dzp<best){best=dzp;nrm=Vec3(0,0,1);}
          if(dzn<best){best=dzn;nrm=Vec3(0,0,-1);}
          if(dyp<best){best=dyp;nrm=Vec3(0,1,0);}
          if(dyn<best){best=dyn;nrm=Vec3(0,-1,0);}
          float pen = best + radius;
          pos += nrm * pen;
          any = true;
          if(contacts && ncontacts<maxContacts){
            contacts[ncontacts].point = boxPoint; contacts[ncontacts].normal = nrm;
            contacts[ncontacts].depth = pen; contacts[ncontacts].collider=(int)i; contacts[ncontacts].surface=c.surface;
            ++ncontacts;
          }
          capsuleSegment(pos, radius, height, s0, s1);
          capBox.mn = Vec3(pos.x-radius, pos.y, pos.z-radius);
          capBox.mx = Vec3(pos.x+radius, pos.y+height, pos.z+radius);
          continue;
        }
        float pen = radius - dist;
        pos += nrm * pen;
        any = true;
        if(contacts && ncontacts<maxContacts){
          contacts[ncontacts].point = boxPoint; contacts[ncontacts].normal = nrm;
          contacts[ncontacts].depth = pen; contacts[ncontacts].collider=(int)i; contacts[ncontacts].surface=c.surface;
          ++ncontacts;
        }
      } else {
        // slope: sphere-vs-plane for the capsule's bottom and top spheres, plus the middle
        float bestPen = 0; Vec3 bestN(0,1,0); Vec3 bestP;
        for(int k=0;k<3;k++){
          Vec3 sp = (k==0)? s0 : ((k==1)? s1 : (s0+s1)*0.5f);
          Vec3 q = sp - c.planeNormal * ((sp - c.planePoint).dot(c.planeNormal));
          if(q.x < c.box.mn.x || q.x > c.box.mx.x || q.z < c.box.mn.z || q.z > c.box.mx.z) continue;
          float sd = (sp - q).dot(c.planeNormal);
          if(sd < radius){
            float pen = radius - sd;
            if(pen > bestPen){ bestPen = pen; bestN = c.planeNormal; bestP = q; }
          }
        }
        if(bestPen <= 0) continue;
        pos += bestN * bestPen;
        any = true;
        if(contacts && ncontacts<maxContacts){
          contacts[ncontacts].point = bestP; contacts[ncontacts].normal = bestN;
          contacts[ncontacts].depth = bestPen; contacts[ncontacts].collider=(int)i; contacts[ncontacts].surface=c.surface;
          ++ncontacts;
        }
      }
      capsuleSegment(pos, radius, height, s0, s1);
      capBox.mn = Vec3(pos.x-radius, pos.y, pos.z-radius);
      capBox.mx = Vec3(pos.x+radius, pos.y+height, pos.z+radius);
    }
    if(!any) break;
  }
  return ncontacts;
}

bool CollisionWorld::capsuleOverlaps(const Vec3& pos, float radius, float height) const {
  Vec3 s0,s1; capsuleSegment(pos, radius, height, s0, s1);
  for(size_t i=0;i<cols_.size();++i){
    const Collider& c = cols_[i];
    if(c.shape==Shape::Box){
      Vec3 boxPoint, segPoint;
      segmentVsBox(c.box, s0, s1, boxPoint, segPoint);
      if((segPoint-boxPoint).len() < radius - 1e-4f) return true;
    } else {
      for(int k=0;k<3;k++){
        Vec3 sp = (k==0)? s0 : ((k==1)? s1 : (s0+s1)*0.5f);
        Vec3 q = sp - c.planeNormal * ((sp - c.planePoint).dot(c.planeNormal));
        if(q.x < c.box.mn.x || q.x > c.box.mx.x || q.z < c.box.mn.z || q.z > c.box.mx.z) continue;
        if((sp-q).dot(c.planeNormal) < radius - 1e-4f) return true;
      }
    }
  }
  return false;
}

bool CollisionWorld::probeGround(const Vec3& pos, float radius, float height, float maxDist, float& outDist, Vec3& outNormal, uint32_t& outSurface, int& outCollider) const {
  float best = maxDist;
  bool found=false;
  for(size_t i=0;i<cols_.size();++i){
    const Collider& c = cols_[i];
    // horizontal proximity of the capsule footprint to the collider footprint
    if(pos.x+radius < c.box.mn.x || pos.x-radius > c.box.mx.x) continue;
    if(pos.z+radius < c.box.mn.z || pos.z-radius > c.box.mx.z) continue;
    if(c.shape==Shape::Box){
      float top = c.box.mx.y;
      float gap = pos.y - top;
      if(gap < -0.02f) continue;              // already inside vertically; resolution handles it
      if(gap > best) continue;
      // the capsule must actually be over the box footprint (not just the bounding overlap)
      if(pos.x < c.box.mn.x - radius*0.5f || pos.x > c.box.mx.x + radius*0.5f) continue;
      if(pos.z < c.box.mn.z - radius*0.5f || pos.z > c.box.mx.z + radius*0.5f) continue;
      best = gap; found=true; outDist=gap; outNormal=Vec3(0,1,0); outSurface=c.surface; outCollider=(int)i;
    } else {
      // distance from the capsule bottom point down to the inclined plane
      Vec3 p(pos.x, pos.y, pos.z);
      float sd = (p - c.planePoint).dot(c.planeNormal);
      Vec3 q = p - c.planeNormal*sd;
      if(q.x < c.box.mn.x || q.x > c.box.mx.x || q.z < c.box.mn.z || q.z > c.box.mx.z) continue;
      if(sd < 0) continue;
      float gap = sd / std::max(0.2f, c.planeNormal.y);
      if(gap > best) continue;
      best = gap; found=true; outDist=gap; outNormal=c.planeNormal; outSurface=c.surface; outCollider=(int)i;
    }
  }
  return found;
}

bool CollisionWorld::raycast(const Vec3& origin, const Vec3& dirIn, float maxDist, RayHit& hit) const {
  hit = RayHit();
  Vec3 dir = dirIn.norm();
  float bestT = maxDist;
  bool found=false;
  for(size_t i=0;i<cols_.size();++i){
    const Collider& c = cols_[i];
    if(c.shape==Shape::Box){
      float tmin=0, tmax=bestT;
      Vec3 nrm(0,0,0);
      bool ok=true;
      for(int a=0;a<3;a++){
        float o = (a==0)?origin.x:((a==1)?origin.y:origin.z);
        float d = (a==0)?dir.x:((a==1)?dir.y:dir.z);
        float mn = (a==0)?c.box.mn.x:((a==1)?c.box.mn.y:c.box.mn.z);
        float mx = (a==0)?c.box.mx.x:((a==1)?c.box.mx.y:c.box.mx.z);
        if(std::fabs(d) < 1e-8f){ if(o<mn||o>mx){ ok=false; break; } continue; }
        float t1=(mn-o)/d, t2=(mx-o)/d;
        float sign = -1.0f;
        if(t1>t2){ float tmp=t1;t1=t2;t2=tmp; sign=1.0f; }
        if(t1>tmin){ tmin=t1; nrm=Vec3(a==0?sign:0, a==1?sign:0, a==2?sign:0); }
        if(t2<tmax) tmax=t2;
        if(tmin>tmax){ ok=false; break; }
      }
      if(!ok || tmin<=0 || tmin>=bestT) continue;
      bestT=tmin; found=true;
      hit.hit=true; hit.t=tmin; hit.point = origin + dir*tmin; hit.normal=nrm; hit.collider=(int)i; hit.surface=c.surface;
    } else {
      float denom = dir.dot(c.planeNormal);
      if(std::fabs(denom) < 1e-8f) continue;
      float t = (c.planePoint - origin).dot(c.planeNormal)/denom;
      if(t<=0 || t>=bestT) continue;
      Vec3 p = origin + dir*t;
      if(p.x < c.box.mn.x || p.x > c.box.mx.x || p.z < c.box.mn.z || p.z > c.box.mx.z) continue;
      bestT=t; found=true;
      hit.hit=true; hit.t=t; hit.point=p; hit.normal=c.planeNormal; hit.collider=(int)i; hit.surface=c.surface;
    }
  }
  return found;
}

} // namespace tag
