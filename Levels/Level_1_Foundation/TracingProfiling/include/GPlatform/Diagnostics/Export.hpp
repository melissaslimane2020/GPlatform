#pragma once

// Public visibility contract for the Level 1 diagnostics library.
#if defined(_WIN32) && defined(GPLATFORM_DIAGNOSTICS_SHARED)
#  if defined(GPLATFORM_DIAGNOSTICS_BUILD)
#    define GPLATFORM_DIAGNOSTICS_API __declspec(dllexport)
#  else
#    define GPLATFORM_DIAGNOSTICS_API __declspec(dllimport)
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define GPLATFORM_DIAGNOSTICS_API __attribute__((visibility("default")))
#else
#  define GPLATFORM_DIAGNOSTICS_API
#endif
