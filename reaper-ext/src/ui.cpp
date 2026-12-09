#include "ui.h"

#include <cstdio>
#include <memory>
#include <string>

#include "inspector.h"
#include "web_actions.h"

#include <choc/gui/choc_WebView.h>
#include "workspace_assets.h"

#ifdef __APPLE__
#include "swell-dlggen.h"
#endif

namespace {
HWND g_window = nullptr;
SproutWorkspaceDispatch g_workspaceDispatch = nullptr;
std::unique_ptr<choc::ui::WebView> g_webview;
std::string g_pendingPage;
// SWELL uses the same timer API on macOS; keep the IDs shared so the dialog
// proc can handle both hosts.
constexpr UINT_PTR kSelectionTimer = 1;
constexpr UINT_PTR kResizeTimer = 2;
MediaTrack* g_lastTrack = nullptr;
bool g_webviewReady = false;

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

void showPage(choc::ui::WebView& webview, const std::string& page) {
  if (page.empty()) return;
  // setHTML is asynchronous on some platforms; wait until the page defines
  // sproutOpenPage before switching to the requested workspace page.
  webview.evaluateJavascript(
      "(function(page){let n=0;const t=setInterval(()=>{"
      "if(window.sproutOpenPage){window.sproutOpenPage(page);clearInterval(t);}"
      "else if(++n>40){clearInterval(t);}},100);})(" +
      choc::json::toString(choc::value::Value(page)) + ");");
}

void resizeWorkspace(HWND window) {
  if (!g_webview) return;
  RECT area{};
  GetClientRect(window, &area);
  auto* child = static_cast<HWND>(g_webview->getViewHandle());
  if (child != nullptr) {
    SetWindowPos(child, nullptr, 0, 0, area.right - area.left,
                 area.bottom - area.top, SWP_NOZORDER | SWP_NOACTIVATE);
  }
}

void createWorkspace(HWND window, SproutWorkspaceDispatch dispatch) {
  g_workspaceDispatch = dispatch;
  choc::ui::WebView::Options options;
  options.enableDebugMode = true;
  options.acceptsFirstMouseClick = true;
  options.webviewIsReady = [window](choc::ui::WebView& webview) {
    g_webviewReady = true;
    g_lastTrack = sprout::inspector::activeTrack();
    webview.bind(
        "sproutCommand",
        [](const choc::value::ValueView& args) -> choc::value::Value {
          std::string command;
          if (args.isArray() && args.size() > 0) {
            command = args[0].getWithDefault<std::string>("");
          }
          if (!command.empty() && g_workspaceDispatch != nullptr) {
            g_workspaceDispatch(command.c_str());
          }
          return choc::value::Value(true);
        });
    webview.bind(
        "sproutRequest",
        [](const choc::value::ValueView& args) -> choc::value::Value {
          if (!args.isArray() || args.size() == 0) {
            return choc::value::createObject({}, "ok", false, "error",
                                             "Missing request.");
          }
          const std::string request =
              args[0].getWithDefault<std::string>("");
          MediaTrack* track = sprout::inspector::activeTrack();
          if (request == "parametersState") {
            return sprout::web_actions::parametersState(track);
          }
          if (request == "context") {
            return sprout::web_actions::contextState(track);
          }
          if (request == "eventList") {
            return sprout::web_actions::eventListState(track);
          }
          if (request == "focusEvent") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing event payload.");
            }
            return sprout::web_actions::focusEvent(track, args[1]);
          }
          if (request == "focusLayer") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing layer payload.");
            }
            return sprout::web_actions::focusLayer(track, args[1]);
          }
          if (request == "showAllEvents") {
            return sprout::web_actions::showAllEvents(track);
          }
          if (request == "addParameter") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing parameter payload.");
            }
            return sprout::web_actions::addParameter(track, args[1]);
          }
          if (request == "addStandardFx") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing FX payload.");
            }
            return sprout::web_actions::addStandardFx(track, args[1]);
          }
          if (request == "updateParameter") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing parameter payload.");
            }
            return sprout::web_actions::updateParameter(track, args[1]);
          }
          if (request == "standardFxState") {
            return sprout::web_actions::standardFxState(track);
          }
          if (request == "eventState") {
            return sprout::web_actions::eventState(track);
          }
          if (request == "updateEvent") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing event payload.");
            }
            return sprout::web_actions::updateEvent(track, args[1]);
          }
          if (request == "scatterState") {
            return sprout::web_actions::scatterState(track);
          }
          if (request == "updateScatter") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing scatter payload.");
            }
            return sprout::web_actions::updateScatter(track, args[1]);
          }
          if (request == "playlistState") {
            return sprout::web_actions::playlistState(track);
          }
          if (request == "updatePlaylist") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing playlist payload.");
            }
            return sprout::web_actions::updatePlaylist(track, args[1]);
          }
          if (request == "updateStandardFx") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing FX payload.");
            }
            return sprout::web_actions::updateStandardFx(track, args[1]);
          }
          if (request == "removeStandardFx") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing FX payload.");
            }
            return sprout::web_actions::removeStandardFx(track, args[1]);
          }
          if (request == "removeParameter") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing parameter payload.");
            }
            return sprout::web_actions::removeParameter(track, args[1]);
          }
          return choc::value::createObject({}, "ok", false, "error",
                                           "Unknown request.");
        });
    webview.setHTML(kSproutWorkspaceHtml);
    auto* child = static_cast<HWND>(webview.getViewHandle());
    if (child != nullptr) {
      SetParent(child, window);
      ShowWindow(child, SW_SHOW);
      resizeWorkspace(window);
    }
    showPage(webview, g_pendingPage);
  };
  g_webview = std::make_unique<choc::ui::WebView>(options);
}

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
      if (g_webview == nullptr) paint(window);
      return 0;
    case WM_SIZE:
      resizeWorkspace(window);
      return 0;
    case WM_TIMER:
      if (wParam == kSelectionTimer && g_webviewReady && g_webview) {
        MediaTrack* track = sprout::inspector::activeTrack();
        if (track != g_lastTrack) {
          g_lastTrack = track;
          g_webview->evaluateJavascript(
              "window.sproutContextChanged && window.sproutContextChanged();");
        }
      } else if (wParam == kResizeTimer) {
        KillTimer(window, kResizeTimer);
        resizeWorkspace(window);
      }
      return 0;
    case WM_CLOSE:
      ShowWindow(window, SW_HIDE);
      return 0;
    case WM_DESTROY:
      KillTimer(window, kSelectionTimer);
      KillTimer(window, kResizeTimer);
      g_webviewReady = false;
      g_webview.reset();
      return 0;
    default:
      return DefWindowProc(window, message, wParam, lParam);
  }
}

void ensureWindow(HWND parent, HINSTANCE instance,
                  SproutWorkspaceDispatch dispatch) {
  if (g_window != nullptr) {
    g_workspaceDispatch = dispatch;
    return;
  }

#ifdef _WIN32
  (void)parent;
  WNDCLASSEXW window_class{};
  window_class.cbSize = sizeof(window_class);
  window_class.lpfnWndProc = browserProc;
  window_class.hInstance = instance;
  window_class.lpszClassName = L"SproutBrowserWindow";
  RegisterClassExW(&window_class);

  g_window = CreateWindowExW(0, L"SproutBrowserWindow", L"Sprout Workspace",
                             WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                             820, 640, nullptr, nullptr, instance, nullptr);
  if (g_window != nullptr) {
    createWorkspace(g_window, dispatch);
    SetTimer(g_window, kSelectionTimer, 250, nullptr);
  }
#else
  (void)instance;
  // REAPER dock windows are child dialogs of the main window.
  g_window = CreateDialog(nullptr, MAKEINTRESOURCE(kBrowserDialogId), parent,
                          reinterpret_cast<DLGPROC>(browserProc));
  if (g_window != nullptr) {
    createWorkspace(g_window, dispatch);
    SetTimer(g_window, kSelectionTimer, 250, nullptr);
  }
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

SproutShowResult sproutShowBrowser(const SproutUiHost& host,
                                   SproutWorkspaceDispatch dispatch,
                                   const char* initialPage) {
#ifdef _WIN32
  HINSTANCE instance = GetModuleHandleW(nullptr);
#else
  HINSTANCE instance = nullptr;
#endif
  g_pendingPage = initialPage != nullptr ? initialPage : "";
  ensureWindow(host.mainWindow, instance, dispatch);

  if (g_webview && !g_pendingPage.empty()) {
    showPage(*g_webview, g_pendingPage);
  }

  if (g_window == nullptr) return SproutShowResult::NoWindow;

  logWindow(host, "created");

  if (host.dockWindowAddEx != nullptr) {
    host.dockWindowAddEx(g_window, "Sprout", "sprout-browser-2", true);
    ShowWindow(g_window, SW_SHOW);
    if (host.dockWindowActivate != nullptr) host.dockWindowActivate(g_window);
    resizeWorkspace(g_window);
    SetTimer(g_window, kResizeTimer, 50, nullptr);
    SetFocus(g_window);
    logWindow(host, "docked (DockWindowAddEx)");
    return SproutShowResult::DockedWithEx;
  }

  if (host.dockWindowAdd != nullptr) {
    host.dockWindowAdd(g_window, "Sprout", 0, true);
    ShowWindow(g_window, SW_SHOW);
    if (host.dockWindowActivate != nullptr) host.dockWindowActivate(g_window);
    resizeWorkspace(g_window);
    SetTimer(g_window, kResizeTimer, 50, nullptr);
    SetFocus(g_window);
    logWindow(host, "docked (DockWindowAdd)");
    return SproutShowResult::DockedWithLegacy;
  }

  return SproutShowResult::NoDockApi;
}
