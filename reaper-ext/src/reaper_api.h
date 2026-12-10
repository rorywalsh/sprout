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
#define REAPERAPI_WANT_SetMediaItemInfo_Value
#define REAPERAPI_WANT_GetTrackGUID
#define REAPERAPI_WANT_guidToString
#define REAPERAPI_WANT_GetActiveTake
#define REAPERAPI_WANT_GetMediaItemTake_Source
#define REAPERAPI_WANT_GetMediaSourceFileName
#define REAPERAPI_WANT_GetSetMediaItemInfo_String
#define REAPERAPI_WANT_GetSetMediaItemTakeInfo_String
#define REAPERAPI_WANT_AddMediaItemToTrack
#define REAPERAPI_WANT_AddTakeToMediaItem
#define REAPERAPI_WANT_SetMediaItemTake_Source
#define REAPERAPI_WANT_DeleteTrackMediaItem
#define REAPERAPI_WANT_DeleteTrack
#define REAPERAPI_WANT_SetTrackSelected
#define REAPERAPI_WANT_GetTrackEnvelopeByChunkName
#define REAPERAPI_WANT_GetTrackEnvelopeByName
#define REAPERAPI_WANT_InsertEnvelopePoint
#define REAPERAPI_WANT_DeleteEnvelopePointRange
#define REAPERAPI_WANT_Envelope_SortPoints
#define REAPERAPI_WANT_GetGlobalAutomationOverride
#define REAPERAPI_WANT_SetGlobalAutomationOverride
#define REAPERAPI_WANT_GetSetEnvelopeInfo_String
#define REAPERAPI_WANT_CountEnvelopePoints
#define REAPERAPI_WANT_GetMediaItemTakeInfo_Value
#define REAPERAPI_WANT_TrackFX_GetCount
#define REAPERAPI_WANT_TrackFX_GetFXName
#define REAPERAPI_WANT_TrackFX_AddByName
#define REAPERAPI_WANT_TrackFX_Show
#define REAPERAPI_WANT_GetProjectPath
#define REAPERAPI_WANT_TakeFX_GetCount
#define REAPERAPI_WANT_PCM_Source_CreateFromFile
#define REAPERAPI_WANT_EnumProjects
#define REAPERAPI_WANT_InsertTrackAtIndex
#define REAPERAPI_WANT_SetTrackColor
#define REAPERAPI_WANT_ColorToNative
#define REAPERAPI_WANT_SetOnlyTrackSelected
#define REAPERAPI_WANT_GetSelectedTrack
#define REAPERAPI_WANT_GetLastTouchedTrack
#define REAPERAPI_WANT_GetMousePosition
#define REAPERAPI_WANT_GetTrackFromPoint
#define REAPERAPI_WANT_GetMainHwnd
#define REAPERAPI_WANT_SetEditCurPos
#define REAPERAPI_WANT_GetCursorPosition
#define REAPERAPI_WANT_GetSet_LoopTimeRange
#define REAPERAPI_WANT_GetSetRepeat
#define REAPERAPI_WANT_GetPlayState
#define REAPERAPI_WANT_GetPlayPosition
#define REAPERAPI_WANT_RefreshToolbar
#define REAPERAPI_WANT_CountProjectMarkers
#define REAPERAPI_WANT_EnumProjectMarkers3
#define REAPERAPI_WANT_GetSetProjectInfo
#define REAPERAPI_WANT_GetSetProjectInfo_String
#define REAPERAPI_WANT_Undo_BeginBlock
#define REAPERAPI_WANT_Undo_EndBlock
#define REAPERAPI_WANT_Undo_BeginBlock2
#define REAPERAPI_WANT_Undo_EndBlock2
#define REAPERAPI_WANT_Undo_DoUndo2
#define REAPERAPI_WANT_Main_OnCommand
#define REAPERAPI_WANT_GetMediaItem_Track
#define REAPERAPI_WANT_MoveMediaItemToTrack
#define REAPERAPI_WANT_TakeFX_Delete
#define REAPERAPI_WANT_GetParentTrack
#define REAPERAPI_WANT_CountSelectedMediaItems
#define REAPERAPI_WANT_GetSelectedMediaItem
#define REAPERAPI_WANT_SetMediaItemSelected
#define REAPERAPI_WANT_SetMediaItemTakeInfo_Value
#define REAPERAPI_WANT_kbd_getTextFromCmd
#define REAPERAPI_WANT_GetUserInputs
#define REAPERAPI_WANT_ShowMessageBox
#define REAPERAPI_WANT_UpdateArrange
#define REAPERAPI_WANT_TrackList_AdjustWindows
#define REAPERAPI_WANT_CSurf_OnScroll
#define REAPERAPI_WANT_GetTrackStateChunk
#define REAPERAPI_WANT_SetTrackStateChunk
#define REAPERAPI_WANT_UpdateTimeline
#define REAPERAPI_WANT_ShowConsoleMsg

#include "reaper_plugin_functions.h"

// `GetUserFileName` (unified file/directory picker, used with mode 3 to choose a
// folder) is absent from older builds such as 7.48. Resolve it optionally so the
// extension still loads everywhere, and fall back to a typed path.
using SproutGetUserFileNameFn = bool (*)(int mode, const char* caption,
                                         const char* initialFileOrPath,
                                         const char* extensionList, char* out,
                                         int outSize);
extern SproutGetUserFileNameFn SproutGetUserFileName;
