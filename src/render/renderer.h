#pragma once
#include "gl_api.h"
#include "../core/math.h"
#include <vector>
#include <string>

namespace tag {

struct SceneVertex { float px,py,pz; float nx,ny,nz; float r,g,b; };
struct HudVertex   { float px,py; float r,g,b,a; float u,v; };

struct Mesh { GLuint vao=0, vbo=0; int count=0; GLenum mode=GL_TRIANGLES; };

class Renderer {
public:
  bool init();
  void shutdown();

  void setViewport(int w,int h);
  int width() const { return w_; }
  int height() const { return h_; }
  float hudScale() const { return hudScale_; }

  void beginScene(const Mat4& view, const Mat4& proj, Vec3 camPos, Vec3 sunDir, Vec3 fogColor, float fogDensity);
  void drawMesh(const Mesh& m, const Mat4& model);
  // draw calls issued since the last beginScene(): what a profiling pass reports
  int drawCalls() const { return drawCalls_; }
  void resetDrawCalls(){ drawCalls_ = 0; }
  void endScene();

  void beginHud();
  void drawRect(float x,float y,float w,float h, Vec3 color, float alpha);
  void drawText(float x,float y,float scale, Vec3 color,float alpha,const char* text);
  float textWidth(const char* text,float scale) const;
  void endHud();

  // scene-space debug lines (wall normals, ledge markers, contact points)
  void drawLines(const std::vector<SceneVertex>& verts, const Mat4& model);
  void drawDynamicTris(const std::vector<SceneVertex>& verts, const Mat4& model);

  Mesh createMesh(const std::vector<SceneVertex>& verts);
  void destroyMesh(Mesh& m);

  bool screenshot(const char* path);   // writes a binary PPM (P6) of the current framebuffer

  const char* glVersion() const { return glVersion_; }
  const char* glRenderer() const { return glRenderer_; }

  // A one-page report of everything the render path depends on, written next to the exe so a
  // player can send it back. This is how a driver difference gets diagnosed instead of guessed.
  bool writeDiagnostics(const char* path, const Mesh& worldMesh);
  void noteBodyDraw(int verts);

private:
  GLuint sceneProg_=0, hudProg_=0, fontTex_=0, hudVao_=0, hudVbo_=0, lineVao_=0, lineVbo_=0;
  // Character bodies get their own buffer. They used to share the debug-line buffer, which is
  // one of the things a strict driver can reject, and it made the two paths impossible to tell apart.
  GLuint bodyVao_=0, bodyVbo_=0;
  int bodyCapacityVerts_=0;
  int bodyDrawCalls_=0, bodyVertsLast_=0, bodyVertsMax_=0;
  unsigned bodyGlError_=0;
  int sceneLinked_=0, hudLinked_=0;
  char glslVersion_[128] = "unknown";
  GLint suMVP_=0, suModel_=0, suSun_=0, suCam_=0, suFog_=0, suFogCol_=0;
  GLint huProj_=0, huUseTex_=0, huTex_=0;
  int w_=1280, h_=720;
  float hudScale_=1.0f;
  int drawCalls_=0;
  std::vector<HudVertex> hudVerts_;
  std::vector<HudVertex> hudRects_;
  std::vector<SceneVertex> lineVerts_;
  char glVersion_[128]={0}, glRenderer_[128]={0};
};

// Geometry helpers -----------------------------------------------------------
void pushBox(std::vector<SceneVertex>& out, const AABB& b, Vec3 color);
void pushQuad(std::vector<SceneVertex>& out, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 color);
void pushTri(std::vector<SceneVertex>& out, Vec3 a, Vec3 b, Vec3 c, Vec3 color);
void pushLineBox(std::vector<SceneVertex>& out, const AABB& b, Vec3 color);

} // namespace tag
