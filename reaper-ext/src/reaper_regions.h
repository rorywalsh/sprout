#pragma once

#include "platform.h"

class ProjectMarker;

namespace sprout::regions {

// Region/marker APIs introduced in recent REAPER 7 builds. They are resolved
// with GetFunc rather than REAPERAPI_WANT_*, so an older REAPER still loads the
// extension and simply reports that segment authoring is unavailable.
using NumFn = int (*)(ReaProject*);
using GetFn = ProjectMarker* (*)(ReaProject*, int, const char*);
using ValueFn = double (*)(ReaProject*, ProjectMarker*, const char*);
using StringFn = bool (*)(ReaProject*, ProjectMarker*, const char*, char*, bool);

extern NumFn getNum;
extern GetFn get;
extern ValueFn getValue;
extern StringFn getString;

void load(reaper_plugin_info_t* rec);

bool available();

}  // namespace sprout::regions
