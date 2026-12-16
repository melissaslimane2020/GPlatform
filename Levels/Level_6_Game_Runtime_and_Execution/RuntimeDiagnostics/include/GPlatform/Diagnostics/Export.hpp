#pragma once
#if defined(_WIN32) && defined(GPLATFORM_DIAGNOSTICS_SHARED)
# if defined(GPLATFORM_DIAGNOSTICS_EXPORTS)
#  define GPLATFORM_DIAGNOSTICS_API __declspec(dllexport)
# else
#  define GPLATFORM_DIAGNOSTICS_API __declspec(dllimport)
# endif
#else
# define GPLATFORM_DIAGNOSTICS_API
#endif
