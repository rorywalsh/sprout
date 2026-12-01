#include "ui.h"

#include <cstdio>

#ifdef __APPLE__
#include "swell-dlggen.h"
#endif

namespace {
HWND g_window = nullptr;

#ifdef __APPLE__
constexpr int kBrowserDialogId = 1001;

void browserDialogCreate(HWND, int) {}

// SWELL needs a registered dialog resource to create a top-level window; control
// creation is empty, the window paints its placeholder text itself.
SWELL_DialogRegHelper g_browser_dialog(&SWELL_curmodule_dialogresource_head,
                                       browserDialogCreate, kBrowserDialogId,
                                       SWELL_DLG_WS_RESIZABLE | SWELL_DLG_WS_DEFAULT_SCALING,
                                       "Sprout", 720, 480, 1.0, 1.0);
#endif

#ifdef _WIN32
#define SPROUT_WINDOW_PROC LRESULT CALLBACK
#else
#define SPROUT_WINDOW_PROC INT_PTR
#endif

void paint(HWND window) {
  PAINTSTRUCT paint_state{};
  HDC device = BeginPaint(window, &paint_state);
  RECT area{};
  GetClientRect(window, &area);

  SetTextColor(device, 0xFFFFFF);
  SetBkMode(device, TRANSPARENT);

#ifdef _WIN32
  DrawTextW(device, L"Sprout - native scaffold", -1, &area,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
#else
  DrawText(device, "Sprout - native scaffold", -1, &area,
           DT_CENTER | DT_VCENTER | DT_SINGLELINE);
#endif

  EndPaint(window, &paint_state);
}

SPROUT_WINDOW_PROC browserProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_PAINT:
      paint(window);
      return 0;
    case WM_CLOSE:
      ShowWindow(window, SW_HIDE);
      return 0;
    default:
      return DefWindowProc(window, message, wParam, lParam);
  }
}

void ensureWindow(HWND parent, HINSTANCE instance) {
  if (g_window != nullptr) return;

#ifdef _WIN32
  (void)parent;
  WNDCLASSEXW window_class{};
  window_class.cbSize = sizeof(window_class);
  window_class.lpfnWndProc = browserProc;
  window_class.hInstance = instance;
  window_class.lpszClassName = L"SproutBrowserWindow";
  RegisterClassExW(&window_class);

  g_window = CreateWindowExW(0, L"SproutBrowserWindow", L"Sprout", WS_OVERLAPPEDWINDOW,
                             CW_USEDEFAULT, CW_USEDEFAULT, 720, 480, nullptr, nullptr, instance,
                             nullptr);
#else
  (void)instance;
  // REAPER dock windows are child dialogs of the main window.
  g_window = CreateDialog(nullptr, MAKEINTRESOURCE(kBrowserDialogId), parent,
                          reinterpret_cast<DLGPROC>(browserProc));
#endif
}
void logWindow(const SproutUiHost& host, const char* stage) {
  if (host.log == nullptr) return;
  RECT rect{};
  GetWindowRect(g_window, &rect);
  char message[256];
  std::snprintf(message, sizeof(message),
                "Sprout: browser %s hwnd=%p visible=%d rect=%ld,%ld,%ld,%ld\n", stage,
                static_cast<void*>(g_window), IsWindowVisible(g_window) ? 1 : 0,
                static_cast<long>(rect.left), static_cast<long>(rect.top),
                static_cast<long>(rect.right), static_cast<long>(rect.bottom));
  host.log(message);
}
}  // namespace

SproutShowResult sproutShowBrowser(const SproutUiHost& host) {
#ifdef _WIN32
  HINSTANCE instance = GetModuleHandleW(nullptr);
#else
  HINSTANCE instance = nullptr;
#endif
  ensureWindow(host.mainWindow, instance);

  if (g_window == nullptr) return SproutShowResult::NoWindow;

  logWindow(host, "created");

  if (host.dockWindowAddEx != nullptr) {
    host.dockWindowAddEx(g_window, "Sprout", "sprout-browser-2", true);
    ShowWindow(g_window, SW_SHOW);
    if (host.dockWindowActivate != nullptr) host.dockWindowActivate(g_window);
    SetFocus(g_window);
    logWindow(host, "docked (DockWindowAddEx)");
    return SproutShowResult::DockedWithEx;
  }

  if (host.dockWindowAdd != nullptr) {
    host.dockWindowAdd(g_window, "Sprout", 0, true);
    ShowWindow(g_window, SW_SHOW);
    if (host.dockWindowActivate != nullptr) host.dockWindowActivate(g_window);
    SetFocus(g_window);
    logWindow(host, "docked (DockWindowAdd)");
    return SproutShowResult::DockedWithLegacy;
  }

  return SproutShowResult::NoDockApi;
}
