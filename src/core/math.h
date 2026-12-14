#pragma once
#include <cmath>
#include <algorithm>

namespace tag {

constexpr float PI = 3.14159265358979f;
inline float rad(float d){ return d * (PI/180.0f); }
inline float deg(float r){ return r * (180.0f/PI); }
inline float clampf(float v,float a,float b){ return v<a?a:(v>b?b:v); }
inline float lerpf(float a,float b,float t){ return a + (b-a)*t; }
inline float signf(float v){ return v<0?-1.0f:1.0f; }
// frame-rate independent smoothing
inline float damp(float a,float b,float lambda,float dt){ return lerpf(a,b,1.0f-std::exp(-lambda*dt)); }

struct Vec2 {
  float x=0,y=0;
  Vec2(){} Vec2(float x_,float y_):x(x_),y(y_){}
  Vec2 operator+(const Vec2&o)const{return {x+o.x,y+o.y};}
  Vec2 operator-(const Vec2&o)const{return {x-o.x,y-o.y};}
  Vec2 operator*(float s)const{return {x*s,y*s};}
  float len()const{return std::sqrt(x*x+y*y);}
};

struct Vec3 {
  float x=0,y=0,z=0;
  Vec3(){} Vec3(float x_,float y_,float z_):x(x_),y(y_),z(z_){}
  Vec3 operator+(const Vec3&o)const{return {x+o.x,y+o.y,z+o.z};}
  Vec3 operator-(const Vec3&o)const{return {x-o.x,y-o.y,z-o.z};}
  Vec3 operator-()const{return {-x,-y,-z};}
  Vec3 operator*(float s)const{return {x*s,y*s,z*s};}
  Vec3 operator/(float s)const{return {x/s,y/s,z/s};}
  Vec3& operator+=(const Vec3&o){x+=o.x;y+=o.y;z+=o.z;return *this;}
  Vec3& operator-=(const Vec3&o){x-=o.x;y-=o.y;z-=o.z;return *this;}
  Vec3& operator*=(float s){x*=s;y*=s;z*=s;return *this;}
  float dot(const Vec3&o)const{return x*o.x+y*o.y+z*o.z;}
  Vec3 cross(const Vec3&o)const{return {y*o.z-z*o.y, z*o.x-x*o.z, x*o.y-y*o.x};}
  float len()const{return std::sqrt(x*x+y*y+z*z);}
  float len2()const{return x*x+y*y+z*z;}
  Vec3 norm()const{float l=len(); return l>1e-8f? Vec3{x/l,y/l,z/l} : Vec3{0,0,0};}
  Vec3 flat()const{return {x,0,z};}
};

struct Mat4 {
  float m[16]; // column-major
  Mat4(){ for(int i=0;i<16;i++) m[i]= (i%5==0)?1.0f:0.0f; }
  static Mat4 identity(){ return Mat4(); }
  static Mat4 perspective(float fovyRad,float aspect,float znear,float zfar){
    Mat4 r; for(int i=0;i<16;i++) r.m[i]=0;
    float f = 1.0f/std::tan(fovyRad*0.5f);
    r.m[0]=f/aspect; r.m[5]=f; r.m[10]=(zfar+znear)/(znear-zfar); r.m[11]=-1.0f;
    r.m[14]=(2.0f*zfar*znear)/(znear-zfar);
    return r;
  }
  static Mat4 ortho(float l,float r_,float b,float t,float n,float f){
    Mat4 r; for(int i=0;i<16;i++) r.m[i]=0;
    r.m[0]=2.0f/(r_-l); r.m[5]=2.0f/(t-b); r.m[10]=-2.0f/(f-n);
    r.m[12]=-(r_+l)/(r_-l); r.m[13]=-(t+b)/(t-b); r.m[14]=-(f+n)/(f-n); r.m[15]=1.0f;
    return r;
  }
  static Mat4 lookAt(Vec3 eye,Vec3 center,Vec3 up){
    Vec3 f=(center-eye).norm();
    Vec3 s=f.cross(up).norm();
    Vec3 u=s.cross(f);
    Mat4 r;
    r.m[0]=s.x; r.m[1]=u.x; r.m[2]=-f.x; r.m[3]=0;
    r.m[4]=s.y; r.m[5]=u.y; r.m[6]=-f.y; r.m[7]=0;
    r.m[8]=s.z; r.m[9]=u.z; r.m[10]=-f.z; r.m[11]=0;
    r.m[12]=-s.dot(eye); r.m[13]=-u.dot(eye); r.m[14]=f.dot(eye); r.m[15]=1;
    return r;
  }
  static Mat4 translate(Vec3 t){
    Mat4 r; r.m[12]=t.x; r.m[13]=t.y; r.m[14]=t.z; return r;
  }
  Mat4 operator*(const Mat4&o)const{
    Mat4 r;
    for(int c=0;c<4;c++) for(int row=0;row<4;row++){
      float s=0; for(int k=0;k<4;k++) s += m[k*4+row]*o.m[c*4+k];
      r.m[c*4+row]=s;
    }
    return r;
  }
};

struct AABB {
  Vec3 mn, mx;
  Vec3 center() const { return (mn+mx)*0.5f; }
  Vec3 size() const { return mx-mn; }
};

} // namespace tag
