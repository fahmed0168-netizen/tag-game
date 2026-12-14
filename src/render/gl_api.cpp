#include "gl_api.h"

#define X(type, name) type tag_##name = nullptr;
TAG_GL_FUNCS(X)
#undef X

bool glLoadFunctions(GLProcLoader loader, const char** missingOut){
  if(missingOut) *missingOut = nullptr;
  int missing = 0;
  const char* firstMissing = nullptr;
#define X(type, name) \
  if(!tag_##name){ tag_##name = (type)loader(#name); } \
  if(!tag_##name){ if(!firstMissing) firstMissing = #name; ++missing; }
  TAG_GL_FUNCS(X)
#undef X
  if(missing){ if(missingOut) *missingOut = firstMissing; return false; }
  return true;
}
