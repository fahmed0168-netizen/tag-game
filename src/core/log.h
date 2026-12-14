#pragma once
#include <cstdio>
#include <cstdarg>
#include <string>
namespace tag {
void logInit(const char* path);
void logShutdown();
void logLine(const char* fmt, ...);
}
