#pragma once

#ifdef _WIN32
  #ifdef NEXAS_BUILD_DLL
    #define NEXAS_API __declspec(dllexport)
  #else
    #define NEXAS_API __declspec(dllimport)
  #endif
#else
  #define NEXAS_API __attribute__((visibility("default")))
#endif
