#pragma once

#include <cstdarg>
#include <cstdio>
#include <iostream>

namespace loongrisc {

inline void tracef(const char* fmt, ...) {
  char buffer[320];
  va_list args;
  va_start(args, fmt);
  std::vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);
  std::cout << buffer;
}

} // namespace loongrisc
