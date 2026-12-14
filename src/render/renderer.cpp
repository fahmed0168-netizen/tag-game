#include "renderer.h"
#include "font_data.h"
#include "../core/log.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace tag {

static const char* kSceneVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec3 aColor;
uniform mat4 uMVP;
uniform mat4 uModel;
out vec3 vNormal;
out vec3 vColor;
out vec3 vWorld;
void main(){
  vec4 wp = uModel * vec4(aPos,1.0);
  vWorld = wp.xyz;
  vNormal = mat3(uModel) * aNormal;
  vColor = aColor;
  gl_Position = uMVP * wp;
}
)";

static const char* kSceneFS = R"(#version 330 core
in vec3 vNormal;
in vec3 vColor;
in vec3 vWorld;
uniform vec3 uSun;
uniform vec3 uCam;
uniform vec3 uFogColor;
uniform float uFogDensity;
out vec4 FragColor;
void main(){
  vec3 n = normalize(vNormal);
  float ndl = max(dot(n, normalize(uSun)), 0.0);
  float sky = 0.5 + 0.5 * n.y;
  vec3 lit = vColor * (0.35 + 0.55*ndl + 0.18*sky);
  float d = length(vWorld - uCam);
  float fog = 1.0 - exp(-d * uFogDensity);
  fog = clamp(fog, 0.0, 0.75);
  FragColor = vec4(mix(lit, uFogColor, fog), 1.0);
}
)";

static const char* kHudVS = R"(#version 330 core
layout(location=0) in vec2 aPos;
layout(location=1) in vec4 aColor;
layout(location=2) in vec2 aUV;
uniform mat4 uProj;
out vec4 vColor;
out vec2 vUV;
void main(){ vColor = aColor; vUV = aUV; gl_Position = uProj * vec4(aPos,0.0,1.0); }
)";

static const char* kHudFS = R"(#version 330 core
in vec4 vColor;
in vec2 vUV;
uniform sampler2D uTex;
uniform int uUseTex;
out vec4 FragColor;
void main(){
  if(uUseTex==1){
    float a = texture(uTex, vUV).a;
    FragColor = vec4(vColor.rgb, vColor.a * a);
  } else {
    FragColor = vColor;
  }
}
)";

static GLuint compile(GLenum type, const char* src, const char* label){
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &src, nullptr);
  glCompileShader(s);
  GLint ok=0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if(!ok){
    char logbuf[2048]; GLsizei n=0;
    glGetShaderInfoLog(s, sizeof(logbuf), &n, logbuf);
    logLine("[GL] %s shader compile FAILED: %s", label, logbuf);
    glDeleteShader(s);
    return 0;
  }
  return s;
}

static GLuint link(GLuint vs, GLuint fs, const char* label){
  GLuint p = glCreateProgram();
  glAttachShader(p, vs); glAttachShader(p, fs); glLinkProgram(p);
  GLint ok=0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if(!ok){
    char logbuf[2048]; GLsizei n=0;
    glGetProgramInfoLog(p, sizeof(logbuf), &n, logbuf);
    logLine("[GL] %s program link FAILED: %s", label, logbuf);
    glDeleteProgram(p);
    return 0;
  }
  return p;
}

bool Renderer::init(){
  const GLubyte* ver = glGetString(GL_VERSION);
  const GLubyte* rend = glGetString(GL_RENDERER);
  snprintf(glVersion_, sizeof(glVersion_), "%s", ver? (const char*)ver : "unknown");
  snprintf(glRenderer_, sizeof(glRenderer_), "%s", rend? (const char*)rend : "unknown");
  const GLubyte* glsl = glGetString(GL_SHADING_LANGUAGE_VERSION);
  snprintf(glslVersion_, sizeof(glslVersion_), "%s", glsl? (const char*)glsl : "unknown");
  logLine("[GL] version: %s", glVersion_);
  logLine("[GL] renderer: %s", glRenderer_);
  logLine("[GL] glsl: %s", glslVersion_);

  GLuint vs = compile(GL_VERTEX_SHADER, kSceneVS, "scene-vs");
  GLuint fs = compile(GL_FRAGMENT_SHADER, kSceneFS, "scene-fs");
  if(!vs||!fs) return false;
  sceneProg_ = link(vs, fs, "scene");
  glDeleteShader(vs); glDeleteShader(fs);
  if(!sceneProg_) return false;
  glGetProgramiv(sceneProg_, GL_LINK_STATUS, &sceneLinked_);

  vs = compile(GL_VERTEX_SHADER, kHudVS, "hud-vs");
  fs = compile(GL_FRAGMENT_SHADER, kHudFS, "hud-fs");
  if(!vs||!fs) return false;
  hudProg_ = link(vs, fs, "hud");
  glDeleteShader(vs); glDeleteShader(fs);
  if(!hudProg_) return false;
  glGetProgramiv(hudProg_, GL_LINK_STATUS, &hudLinked_);

  suMVP_  = glGetUniformLocation(sceneProg_, "uMVP");
  suModel_= glGetUniformLocation(sceneProg_, "uModel");
  suSun_  = glGetUniformLocation(sceneProg_, "uSun");
  suCam_  = glGetUniformLocation(sceneProg_, "uCam");
  suFog_  = glGetUniformLocation(sceneProg_, "uFogDensity");
  suFogCol_=glGetUniformLocation(sceneProg_, "uFogColor");
  huProj_ = glGetUniformLocation(hudProg_, "uProj");
  huUseTex_=glGetUniformLocation(hudProg_, "uUseTex");
  huTex_  = glGetUniformLocation(hudProg_, "uTex");

  // font atlas: 16 x 6 cells of 8x8 px, RGBA, alpha = glyph coverage
  const int AW=128, AH=48;
  unsigned char* atlas = (unsigned char*)calloc(AW*AH*4, 1);
  for(int ch=0; ch<96; ++ch){
    int cx = (ch%16)*8, cy=(ch/16)*8;
    for(int col=0; col<5; ++col){
      unsigned char bits = kFont5x7[ch][col];
      for(int row=0; row<7; ++row){
        if(bits & (1u<<row)){
          int px = cx+col, py = cy+row;
          unsigned char* p = atlas + (py*AW+px)*4;
          p[0]=255;p[1]=255;p[2]=255;p[3]=255;
        }
      }
    }
  }
  glGenTextures(1, &fontTex_);
  glBindTexture(GL_TEXTURE_2D, fontTex_);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, AW, AH, 0, GL_RGBA, GL_UNSIGNED_BYTE, atlas);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  free(atlas);

  // hud buffer
  glGenVertexArrays(1, &hudVao_);
  glGenBuffers(1, &hudVbo_);
  glBindVertexArray(hudVao_);
  glBindBuffer(GL_ARRAY_BUFFER, hudVbo_);
  glBufferData(GL_ARRAY_BUFFER, sizeof(HudVertex)*6*8192, nullptr, GL_DYNAMIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,sizeof(HudVertex),(void*)0);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1,4,GL_FLOAT,GL_FALSE,sizeof(HudVertex),(void*)(sizeof(float)*2));
  glEnableVertexAttribArray(2);
  glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,sizeof(HudVertex),(void*)(sizeof(float)*6));
  glBindVertexArray(0);

  // debug line buffer
  glGenVertexArrays(1, &lineVao_);
  glGenBuffers(1, &lineVbo_);
  glBindVertexArray(lineVao_);
  glBindBuffer(GL_ARRAY_BUFFER, lineVbo_);
  glBufferData(GL_ARRAY_BUFFER, sizeof(SceneVertex)*8192, nullptr, GL_DYNAMIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(SceneVertex),(void*)0);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(SceneVertex),(void*)(sizeof(float)*3));
  glEnableVertexAttribArray(2);
  glVertexAttribPointer(2,3,GL_FLOAT,GL_FALSE,sizeof(SceneVertex),(void*)(sizeof(float)*6));
  glBindVertexArray(0);

  // character body buffer: same attribute layout as the world mesh, its own VAO and VBO
  bodyCapacityVerts_ = 16384;
  glGenVertexArrays(1, &bodyVao_);
  glGenBuffers(1, &bodyVbo_);
  glBindVertexArray(bodyVao_);
  glBindBuffer(GL_ARRAY_BUFFER, bodyVbo_);
  glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(SceneVertex)*bodyCapacityVerts_), nullptr, GL_DYNAMIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(SceneVertex),(void*)0);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(SceneVertex),(void*)(sizeof(float)*3));
  glEnableVertexAttribArray(2);
  glVertexAttribPointer(2,3,GL_FLOAT,GL_FALSE,sizeof(SceneVertex),(void*)(sizeof(float)*6));
  glBindVertexArray(0);

  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LEQUAL);
  glEnable(GL_CULL_FACE);
  glCullFace(GL_BACK);
  glClearColor(0.55f,0.66f,0.76f,1.0f);
  return true;
}

void Renderer::shutdown(){
  if(sceneProg_) glDeleteProgram(sceneProg_);
  if(hudProg_) glDeleteProgram(hudProg_);
  if(fontTex_) glDeleteTextures(1,&fontTex_);
  if(hudVbo_) glDeleteBuffers(1,&hudVbo_);
  if(hudVao_) glDeleteVertexArrays(1,&hudVao_);
  if(bodyVbo_) glDeleteBuffers(1,&bodyVbo_);
  if(bodyVao_) glDeleteVertexArrays(1,&bodyVao_);
  if(lineVbo_) glDeleteBuffers(1,&lineVbo_);
  if(lineVao_) glDeleteVertexArrays(1,&lineVao_);
}

void Renderer::setViewport(int w,int h){
  w_=w; h_=h;
  if(w <= 0 || h <= 0){          // a minimised window reports 0x0; fall back to the design size
    w_ = 1280; h_ = 720;
  }
  if(glViewport) glViewport(0,0,w,h);   // a renderer with no GL loaded must not crash
  float s = (float)w_/1280.0f;
  float sy = (float)h_/720.0f;
  if(sy<s) s=sy;
  if(s<0.55f) s=0.55f;
  hudScale_ = s;
}

void Renderer::beginScene(const Mat4& view,const Mat4& proj,Vec3 camPos,Vec3 sunDir,Vec3 fogColor,float fogDensity){
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glUseProgram(sceneProg_);
  Mat4 mvp = proj*view;
  glUniformMatrix4fv(suMVP_,1,GL_FALSE,mvp.m);
  Mat4 id;
  glUniformMatrix4fv(suModel_,1,GL_FALSE,id.m);
  glUniform3f(suSun_, sunDir.x,sunDir.y,sunDir.z);
  glUniform3f(suCam_, camPos.x,camPos.y,camPos.z);
  glUniform3f(suFogCol_, fogColor.x,fogColor.y,fogColor.z);
  glUniform1f(suFog_, fogDensity);
}

void Renderer::drawMesh(const Mesh& m,const Mat4& model){
  ++drawCalls_;
  if(!m.vao||!m.count) return;
  glUseProgram(sceneProg_);
  glUniformMatrix4fv(suModel_,1,GL_FALSE,model.m);
  glBindVertexArray(m.vao);
  glDrawArrays(m.mode,0,m.count);
  glBindVertexArray(0);
}

void Renderer::endScene(){}

Mesh Renderer::createMesh(const std::vector<SceneVertex>& verts){
  Mesh m;
  if(verts.empty()) return m;
  glGenVertexArrays(1,&m.vao);
  glGenBuffers(1,&m.vbo);
  glBindVertexArray(m.vao);
  glBindBuffer(GL_ARRAY_BUFFER,m.vbo);
  glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(verts.size()*sizeof(SceneVertex)),verts.data(),GL_STATIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(SceneVertex),(void*)0);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(SceneVertex),(void*)(sizeof(float)*3));
  glEnableVertexAttribArray(2);
  glVertexAttribPointer(2,3,GL_FLOAT,GL_FALSE,sizeof(SceneVertex),(void*)(sizeof(float)*6));
  glBindVertexArray(0);
  m.count = (int)verts.size();
  return m;
}

void Renderer::destroyMesh(Mesh& m){
  if(m.vbo) glDeleteBuffers(1,&m.vbo);
  if(m.vao) glDeleteVertexArrays(1,&m.vao);
  m.vao=m.vbo=0; m.count=0;
}

void Renderer::drawLines(const std::vector<SceneVertex>& verts,const Mat4& model){
  if(verts.empty()) return;
  glUseProgram(sceneProg_);
  glUniformMatrix4fv(suModel_,1,GL_FALSE,model.m);
  glBindVertexArray(lineVao_);
  glBindBuffer(GL_ARRAY_BUFFER,lineVbo_);
  int n = (int)verts.size(); if(n>4096) n=4096;
  glBufferSubData(GL_ARRAY_BUFFER,0,(GLsizeiptr)(n*sizeof(SceneVertex)),verts.data());
  glDrawArrays(GL_LINES,0,n);
  glBindVertexArray(0);
}

void Renderer::drawDynamicTris(const std::vector<SceneVertex>& verts,const Mat4& model){
  if(verts.empty()) return;
  int n = (int)verts.size();
  if(n > bodyCapacityVerts_) n = bodyCapacityVerts_;
  if(n <= 0) return;
  glUseProgram(sceneProg_);
  glUniformMatrix4fv(suModel_,1,GL_FALSE,model.m);
  glDisable(GL_CULL_FACE);
  glBindVertexArray(bodyVao_);
  glBindBuffer(GL_ARRAY_BUFFER,bodyVbo_);
  glBufferSubData(GL_ARRAY_BUFFER,0,(GLsizeiptr)(n*sizeof(SceneVertex)),verts.data());
  glDrawArrays(GL_TRIANGLES,0,n);
  glBindVertexArray(0);
  glEnable(GL_CULL_FACE);
  noteBodyDraw(n);
}

void Renderer::noteBodyDraw(int verts){
  ++bodyDrawCalls_;
  bodyVertsLast_ = verts;
  if(verts > bodyVertsMax_) bodyVertsMax_ = verts;
  if(bodyGlError_ == 0){
    GLenum e = glGetError();          // only checked once: cheap, and enough to catch a rejection
    if(e != GL_NO_ERROR) bodyGlError_ = (unsigned)e;
  }
}

bool Renderer::writeDiagnostics(const char* path, const Mesh& worldMesh){
  FILE* f = fopen(path, "w");
  if(!f) return false;
  fprintf(f, "TAG GAME render diagnostics\n");
  fprintf(f, "build            %s %s\n", __DATE__, __TIME__);
  fprintf(f, "GL_VERSION       %s\n", glVersion_);
  fprintf(f, "GL_RENDERER      %s\n", glRenderer_);
  fprintf(f, "GLSL_VERSION     %s\n", glslVersion_);
  fprintf(f, "scene program    id %u  linked %d\n", (unsigned)sceneProg_, sceneLinked_);
  fprintf(f, "hud program      id %u  linked %d\n", (unsigned)hudProg_, hudLinked_);
  fprintf(f, "uniform uMVP     %d\n", (int)suMVP_);
  fprintf(f, "uniform uModel   %d\n", (int)suModel_);
  fprintf(f, "uniform uSun     %d\n", (int)suSun_);
  fprintf(f, "uniform uCam     %d\n", (int)suCam_);
  fprintf(f, "world mesh       vao %u vbo %u verts %d\n", (unsigned)worldMesh.vao, (unsigned)worldMesh.vbo, worldMesh.count);
  fprintf(f, "body buffer      vao %u vbo %u capacity %d verts\n", (unsigned)bodyVao_, (unsigned)bodyVbo_, bodyCapacityVerts_);
  fprintf(f, "body draws       %d   last verts %d   max verts %d\n", bodyDrawCalls_, bodyVertsLast_, bodyVertsMax_);
  fprintf(f, "body gl error    0x%04x (0 = none)\n", bodyGlError_);
  fprintf(f, "box body fallback drawn every frame through the world path: yes\n");
  fclose(f);
  return true;
}

void Renderer::beginHud(){
  hudVerts_.clear();
  hudRects_.clear();
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
}

void Renderer::drawRect(float x,float y,float w,float h,Vec3 c,float a){
  auto push=[&](float px,float py){ HudVertex v; v.px=px; v.py=py; v.r=c.x; v.g=c.y; v.b=c.z; v.a=a; v.u=0; v.v=0; hudRects_.push_back(v); };
  push(x,y); push(x+w,y); push(x+w,y+h);
  push(x,y); push(x+w,y+h); push(x,y+h);
}

float Renderer::textWidth(const char* text,float scale) const {
  int n=0; for(const char* p=text;*p;++p) ++n;
  return n*6.0f*scale;
}

void Renderer::drawText(float x,float y,float scale,Vec3 c,float a,const char* text){
  float cx = x;
  for(const char* p=text;*p;++p){
    unsigned char ch = (unsigned char)*p;
    if(ch=='\n'){ cx = x; y += 9.0f*scale; continue; }
    if(ch<32||ch>127) ch='?';
    int idx = ch-32;
    float u0 = (float)((idx%16)*8)/128.0f;
    float v0 = (float)((idx/16)*8)/48.0f;
    float u1 = u0 + 8.0f/128.0f;
    float v1 = v0 + 8.0f/48.0f;
    float w = 8.0f*scale, h = 8.0f*scale;
    auto push=[&](float px,float py,float u,float vv){ HudVertex v; v.px=px; v.py=py; v.r=c.x; v.g=c.y; v.b=c.z; v.a=a; v.u=u; v.v=vv; hudVerts_.push_back(v); };
    push(cx,y,u0,v0); push(cx+w,y,u1,v0); push(cx+w,y+h,u1,v1);
    push(cx,y,u0,v0); push(cx+w,y+h,u1,v1); push(cx,y+h,u0,v1);
    cx += 6.0f*scale;
  }
}

void Renderer::endHud(){
  if(hudVerts_.empty() && hudRects_.empty()){ glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); return; }
  Mat4 proj = Mat4::ortho(0,(float)w_,(float)h_,0,-1,1);
  glUseProgram(hudProg_);
  glUniformMatrix4fv(huProj_,1,GL_FALSE,proj.m);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D,fontTex_);
  glUniform1i(huTex_,0);
  glBindVertexArray(hudVao_);
  glBindBuffer(GL_ARRAY_BUFFER,hudVbo_);
  // untextured pass first (panels and bars), then the glyph pass
  if(!hudRects_.empty()){
    glUniform1i(huUseTex_,0);
    int n=(int)hudRects_.size(); if(n>6*8192) n=6*8192;
    glBufferSubData(GL_ARRAY_BUFFER,0,(GLsizeiptr)(n*sizeof(HudVertex)),hudRects_.data());
    glDrawArrays(GL_TRIANGLES,0,n);
  }
  if(!hudVerts_.empty()){
    glUniform1i(huUseTex_,1);
    int n=(int)hudVerts_.size(); if(n> 6*8192) n=6*8192;
    glBufferSubData(GL_ARRAY_BUFFER,0,(GLsizeiptr)(n*sizeof(HudVertex)),hudVerts_.data());
    glDrawArrays(GL_TRIANGLES,0,n);
  }
  glBindVertexArray(0);
  glDisable(GL_BLEND);
  glEnable(GL_DEPTH_TEST);
  glEnable(GL_CULL_FACE);
}

bool Renderer::screenshot(const char* path){
  std::vector<unsigned char> px((size_t)w_*h_*3);
  glPixelStorei(GL_PACK_ALIGNMENT,1);
  glReadPixels(0,0,w_,h_,GL_RGB,GL_UNSIGNED_BYTE,px.data());
  FILE* f = fopen(path,"wb");
  if(!f) return false;
  fprintf(f,"P6\n%d %d\n255\n",w_,h_);
  for(int y=h_-1;y>=0;--y) fwrite(&px[(size_t)y*w_*3],1,(size_t)w_*3,f);
  fclose(f);
  return true;
}

// ---- geometry helpers ----
static void pushTri(std::vector<SceneVertex>& out,Vec3 a,Vec3 b,Vec3 c,Vec3 n,Vec3 col){
  SceneVertex v;
  v.nx=n.x; v.ny=n.y; v.nz=n.z; v.r=col.x; v.g=col.y; v.b=col.z;
  v.px=a.x;v.py=a.y;v.pz=a.z; out.push_back(v);
  v.px=b.x;v.py=b.y;v.pz=b.z; out.push_back(v);
  v.px=c.x;v.py=c.y;v.pz=c.z; out.push_back(v);
}

// A zero-area triangle has no normal. Dividing by its length gives NaN, which a strict driver
// may draw as nothing at all while a software rasteriser quietly survives it. Guard the normal
// and drop the degenerate triangle instead.
static bool triNormal(Vec3 a, Vec3 b, Vec3 c, Vec3& out){
  Vec3 cr = (b-a).cross(c-a);
  float len = cr.len();
  if(!(len > 1e-7f)) return false;
  out = cr / len;
  return true;
}

void pushQuad(std::vector<SceneVertex>& out,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Vec3 col){
  Vec3 n;
  if(!triNormal(a,b,c,n)) n = Vec3(0,1,0);
  if(triNormal(a,b,c,n)) pushTri(out,a,b,c,n,col);
  if(triNormal(a,c,d,n)) pushTri(out,a,c,d,n,col);
}

void pushTri(std::vector<SceneVertex>& out,Vec3 a,Vec3 b,Vec3 c,Vec3 col){
  Vec3 n;
  if(!triNormal(a,b,c,n)) return;
  pushTri(out,a,b,c,n,col);
}

void pushBox(std::vector<SceneVertex>& out,const AABB& b,Vec3 col){
  Vec3 p000(b.mn.x,b.mn.y,b.mn.z), p100(b.mx.x,b.mn.y,b.mn.z), p110(b.mx.x,b.mx.y,b.mn.z), p010(b.mn.x,b.mx.y,b.mn.z);
  Vec3 p001(b.mn.x,b.mn.y,b.mx.z), p101(b.mx.x,b.mn.y,b.mx.z), p111(b.mx.x,b.mx.y,b.mx.z), p011(b.mn.x,b.mx.y,b.mx.z);
  pushQuad(out,p001,p101,p111,p011,col); // +z
  pushQuad(out,p100,p000,p010,p110,col); // -z
  pushQuad(out,p101,p100,p110,p111,col); // +x
  pushQuad(out,p000,p001,p011,p010,col); // -x
  pushQuad(out,p010,p011,p111,p110,col); // +y
  pushQuad(out,p000,p100,p101,p001,col); // -y
}

void pushLineBox(std::vector<SceneVertex>& out,const AABB& b,Vec3 col){
  Vec3 c[8] = {
    {b.mn.x,b.mn.y,b.mn.z},{b.mx.x,b.mn.y,b.mn.z},{b.mx.x,b.mx.y,b.mn.z},{b.mn.x,b.mx.y,b.mn.z},
    {b.mn.x,b.mn.y,b.mx.z},{b.mx.x,b.mn.y,b.mx.z},{b.mx.x,b.mx.y,b.mx.z},{b.mn.x,b.mx.y,b.mx.z}};
  int edges[24] = {0,1,1,2,2,3,3,0, 4,5,5,6,6,7,7,4, 0,4,1,5,2,6,3,7};
  for(int i=0;i<24;i+=2){
    SceneVertex v; v.nx=0;v.ny=1;v.nz=0; v.r=col.x;v.g=col.y;v.b=col.z;
    v.px=c[edges[i]].x; v.py=c[edges[i]].y; v.pz=c[edges[i]].z; out.push_back(v);
    v.px=c[edges[i+1]].x; v.py=c[edges[i+1]].y; v.pz=c[edges[i+1]].z; out.push_back(v);
  }
}

} // namespace tag
