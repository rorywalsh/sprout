#pragma once

#include "platform.h"

// Minimal function set: the layout inspector and its logging. Optional dock and
// menu functions are still resolved with GetFunc in entry.cpp.
#define REAPERAPI_MINIMAL
#define REAPERAPI_WANT_AddExtensionsMainMenu
#define REAPERAPI_WANT_CountTracks
#define REAPERAPI_WANT_GetTrack
#define REAPERAPI_WANT_GetTrackName
#define REAPERAPI_WANT_GetMediaTrackInfo_Value
#define REAPERAPI_WANT_SetMediaTrackInfo_Value
#define REAPERAPI_WANT_GetSetMediaTrackInfo_String
#define REAPERAPI_WANT_CountTrackMediaItems
#define REAPERAPI_WANT_GetTrackMediaItem
#define REAPERAPI_WANT_GetMediaItemInfo_Value
#define REAPERAPI_WANT_InsertTrackAtIndex
#define REAPERAPI_WANT_SetTrackColor
#define REAPERAPI_WANT_ColorToNative
#define REAPERAPI_WANT_SetOnlyTrackSelected
#define REAPERAPI_WANT_GetSelectedTrack
#define REAPERAPI_WANT_SetEditCurPos
#define REAPERAPI_WANT_GetCursorPosition
#define REAPERAPI_WANT_CountProjectMarkers
#define REAPERAPI_WANT_EnumProjectMarkers3
#define REAPERAPI_WANT_GetSetProjectInfo_String
#define REAPERAPI_WANT_Undo_BeginBlock
#define REAPERAPI_WANT_Undo_EndBlock
#define REAPERAPI_WANT_UpdateArrange
#define REAPERAPI_WANT_ShowConsoleMsg

#include "reaper_plugin_functions.h"
