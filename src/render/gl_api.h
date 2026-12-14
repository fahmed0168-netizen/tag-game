#pragma once
// OpenGL 3.3 core entry points, resolved at runtime through a platform loader.
// No GL loader library is linked: Windows uses wglGetProcAddress, Linux uses SDL_GL_GetProcAddress.
#include "glcorearb.h"

typedef void* (*GLProcLoader)(const char*);

#define TAG_GL_FUNCS(X) \
  X(PFNGLGENBUFFERSPROC, glGenBuffers) \
  X(PFNGLBINDBUFFERPROC, glBindBuffer) \
  X(PFNGLBUFFERDATAPROC, glBufferData) \
  X(PFNGLBUFFERSUBDATAPROC, glBufferSubData) \
  X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers) \
  X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) \
  X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) \
  X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays) \
  X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
  X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer) \
  X(PFNGLCREATESHADERPROC, glCreateShader) \
  X(PFNGLSHADERSOURCEPROC, glShaderSource) \
  X(PFNGLCOMPILESHADERPROC, glCompileShader) \
  X(PFNGLGETSHADERIVPROC, glGetShaderiv) \
  X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) \
  X(PFNGLCREATEPROGRAMPROC, glCreateProgram) \
  X(PFNGLATTACHSHADERPROC, glAttachShader) \
  X(PFNGLLINKPROGRAMPROC, glLinkProgram) \
  X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) \
  X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) \
  X(PFNGLUSEPROGRAMPROC, glUseProgram) \
  X(PFNGLDELETESHADERPROC, glDeleteShader) \
  X(PFNGLDELETEPROGRAMPROC, glDeleteProgram) \
  X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) \
  X(PFNGLUNIFORM1IPROC, glUniform1i) \
  X(PFNGLUNIFORM1FPROC, glUniform1f) \
  X(PFNGLUNIFORM2FPROC, glUniform2f) \
  X(PFNGLUNIFORM3FPROC, glUniform3f) \
  X(PFNGLUNIFORM4FPROC, glUniform4f) \
  X(PFNGLUNIFORMMATRIX4FVPROC, glUniformMatrix4fv) \
  X(PFNGLDRAWARRAYSPROC, glDrawArrays) \
  X(PFNGLDRAWELEMENTSPROC, glDrawElements) \
  X(PFNGLVIEWPORTPROC, glViewport) \
  X(PFNGLCLEARPROC, glClear) \
  X(PFNGLCLEARCOLORPROC, glClearColor) \
  X(PFNGLENABLEPROC, glEnable) \
  X(PFNGLDISABLEPROC, glDisable) \
  X(PFNGLBLENDFUNCPROC, glBlendFunc) \
  X(PFNGLDEPTHFUNCPROC, glDepthFunc) \
  X(PFNGLCULLFACEPROC, glCullFace) \
  X(PFNGLGETSTRINGPROC, glGetString) \
  X(PFNGLGETINTEGERVPROC, glGetIntegerv) \
  X(PFNGLREADPIXELSPROC, glReadPixels) \
  X(PFNGLPIXELSTOREIPROC, glPixelStorei) \
  X(PFNGLSCISSORPROC, glScissor) \
  X(PFNGLGENTEXTURESPROC, glGenTextures) \
  X(PFNGLBINDTEXTUREPROC, glBindTexture) \
  X(PFNGLTEXIMAGE2DPROC, glTexImage2D) \
  X(PFNGLTEXPARAMETERIPROC, glTexParameteri) \
  X(PFNGLDELETETEXTURESPROC, glDeleteTextures) \
  X(PFNGLACTIVETEXTUREPROC, glActiveTexture) \
  X(PFNGLGETERRORPROC, glGetError)

#define X(type, name) extern type tag_##name;
TAG_GL_FUNCS(X)
#undef X

#define glGenBuffers tag_glGenBuffers
#define glBindBuffer tag_glBindBuffer
#define glBufferData tag_glBufferData
#define glBufferSubData tag_glBufferSubData
#define glDeleteBuffers tag_glDeleteBuffers
#define glGenVertexArrays tag_glGenVertexArrays
#define glBindVertexArray tag_glBindVertexArray
#define glDeleteVertexArrays tag_glDeleteVertexArrays
#define glEnableVertexAttribArray tag_glEnableVertexAttribArray
#define glVertexAttribPointer tag_glVertexAttribPointer
#define glCreateShader tag_glCreateShader
#define glShaderSource tag_glShaderSource
#define glCompileShader tag_glCompileShader
#define glGetShaderiv tag_glGetShaderiv
#define glGetShaderInfoLog tag_glGetShaderInfoLog
#define glCreateProgram tag_glCreateProgram
#define glAttachShader tag_glAttachShader
#define glLinkProgram tag_glLinkProgram
#define glGetProgramiv tag_glGetProgramiv
#define glGetProgramInfoLog tag_glGetProgramInfoLog
#define glUseProgram tag_glUseProgram
#define glDeleteShader tag_glDeleteShader
#define glDeleteProgram tag_glDeleteProgram
#define glGetUniformLocation tag_glGetUniformLocation
#define glUniform1i tag_glUniform1i
#define glUniform1f tag_glUniform1f
#define glUniform2f tag_glUniform2f
#define glUniform3f tag_glUniform3f
#define glUniform4f tag_glUniform4f
#define glUniformMatrix4fv tag_glUniformMatrix4fv
#define glDrawArrays tag_glDrawArrays
#define glDrawElements tag_glDrawElements
#define glViewport tag_glViewport
#define glClear tag_glClear
#define glClearColor tag_glClearColor
#define glEnable tag_glEnable
#define glDisable tag_glDisable
#define glBlendFunc tag_glBlendFunc
#define glDepthFunc tag_glDepthFunc
#define glCullFace tag_glCullFace
#define glGetString tag_glGetString
#define glGetIntegerv tag_glGetIntegerv
#define glReadPixels tag_glReadPixels
#define glPixelStorei tag_glPixelStorei
#define glScissor tag_glScissor
#define glGenTextures tag_glGenTextures
#define glBindTexture tag_glBindTexture
#define glTexImage2D tag_glTexImage2D
#define glTexParameteri tag_glTexParameteri
#define glDeleteTextures tag_glDeleteTextures
#define glActiveTexture tag_glActiveTexture
#define glGetError tag_glGetError

// Returns false and sets *missingOut to the first name that could not be resolved.
bool glLoadFunctions(GLProcLoader loader, const char** missingOut);
