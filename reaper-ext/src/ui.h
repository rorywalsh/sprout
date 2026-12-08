#pragma once

#include "platform.h"

using SproutDockWindowAddEx = void (*)(HWND, const char*, const char*, bool);
using SproutDockWindowAdd = void (*)(HWND, const char*, int, bool);
using SproutDockWindowActivate = void (*)(HWND);
using SproutLog = void (*)(const char*);
using SproutWorkspaceDispatch = void (*)(const char* command);

enum class SproutShowResult { DockedWithEx, DockedWithLegacy, NoWindow, NoDockApi };

struct SproutUiHost {
  HWND mainWindow;
  SproutDockWindowAddEx dockWindowAddEx;
  SproutDockWindowAdd dockWindowAdd;
  SproutDockWindowActivate dockWindowActivate;
  SproutLog log;
};

/** Create the browser window if needed and dock it. */
SproutShowResult sproutShowBrowser(const SproutUiHost& host,
                                   SproutWorkspaceDispatch dispatch = nullptr,
                                   const char* initialPage = nullptr);
