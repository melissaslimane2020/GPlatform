#pragma once
#if defined(_WIN32) && defined(GPLATFORM_EVENTS_SHARED)
# if defined(GPLATFORM_EVENTS_BUILD)
#  define GPLATFORM_EVENTS_API __declspec(dllexport)
# else
#  define GPLATFORM_EVENTS_API __declspec(dllimport)
# endif
#else
# define GPLATFORM_EVENTS_API
#endif
