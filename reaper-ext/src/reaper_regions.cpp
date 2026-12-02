#include "reaper_regions.h"

namespace sprout::regions {

NumFn getNum = nullptr;
GetFn get = nullptr;
ValueFn getValue = nullptr;
StringFn getString = nullptr;

void load(reaper_plugin_info_t* rec) {
  if (rec == nullptr) {
    getNum = nullptr;
    get = nullptr;
    getValue = nullptr;
    getString = nullptr;
    return;
  }

  getNum = reinterpret_cast<NumFn>(rec->GetFunc("GetNumRegionsOrMarkers"));
  get = reinterpret_cast<GetFn>(rec->GetFunc("GetRegionOrMarker"));
  getValue = reinterpret_cast<ValueFn>(rec->GetFunc("GetRegionOrMarkerInfo_Value"));
  getString =
      reinterpret_cast<StringFn>(rec->GetFunc("GetSetRegionOrMarkerInfo_String"));
}

bool available() {
  return getNum != nullptr && get != nullptr && getValue != nullptr &&
         getString != nullptr;
}

}  // namespace sprout::regions
