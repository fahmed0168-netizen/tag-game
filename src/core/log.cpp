#include "log.h"
#include <ctime>
namespace tag {
static FILE* g_fp = nullptr;
static FILE* g_std = nullptr;
void logInit(const char* path){
  g_fp = std::fopen(path, "w");
  g_std = stdout;
}
void logShutdown(){ if(g_fp){ std::fflush(g_fp); std::fclose(g_fp); g_fp=nullptr; } }
void logLine(const char* fmt, ...){
  char buf[2048];
  va_list ap; va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if(g_fp){ std::fprintf(g_fp, "%s\n", buf); std::fflush(g_fp); }
  if(g_std) std::fprintf(g_std, "%s\n", buf);
}
}
