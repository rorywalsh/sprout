#pragma once

#ifdef _WIN32
#include <windows.h>
#else
#define SWELL_PROVIDED_BY_APP 1
#include "swell.h"
#endif

#include "reaper_plugin.h"
