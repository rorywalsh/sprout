#include "ui.h"

#include <cstdio>
#include <memory>
#include <string>

#include "inspector.h"
#include "web_actions.h"

#include <choc/gui/choc_WebView.h>
#include "workspace_assets.h"

#ifdef __APPLE__
#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>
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
id g_clickMonitor = nil;
bool g_webviewHasFocus = false;
NSView* g_webviewFocusView = nil;
bool g_sendEventSwizzled = false;
void (*g_originalSendEvent)(id, SEL, NSEvent*) = nullptr;
#endif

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

// Give the embedded webview keyboard focus. A docked SWELL dialog can otherwise
// keep first-responder status, so clicking a text field never lets the user
// type into it.
void focusWorkspace() {
  if (g_webview) {
    auto* child = static_cast<HWND>(g_webview->getViewHandle());
    if (child != nullptr) {
      if (GetFocus() != child) SetFocus(child);
      return;
    }
  }
  if (g_window != nullptr && GetFocus() != g_window) SetFocus(g_window);
}

#ifdef __APPLE__
// SWELL's application `sendEvent:` sends key-downs into REAPER and can return
// before Cocoa's local monitors run. Intercept at that level: while the last
// click was inside the webview, hand typing to WebKit directly.
void sproutSendEvent(id self, SEL command, NSEvent* event) {
  if (g_webviewHasFocus && g_webviewFocusView != nil && g_webview != nullptr &&
      [event type] == NSEventTypeKeyDown) {
    NSView* view = static_cast<NSView*>(g_webview->getViewHandle());
    NSWindow* window = [view window];
    if (window != nil && [window isKeyWindow]) {
      const NSEventModifierFlags flags =
          [event modifierFlags] & NSEventModifierFlagDeviceIndependentFlagsMask;
      bool forward = true;
      if ((flags & NSEventModifierFlagCommand) != 0) {
        // Keep A/C/X/V/Z/Y for the webview; let other Command shortcuts go to
        // REAPER.
        const unsigned short code = [event keyCode];
        forward = code == 0 || code == 6 || code == 7 || code == 8 ||
                  code == 9 || code == 16;
      }
      if (forward) {
        [g_webviewFocusView keyDown:event];
        return;
      }
    }
  }
  if (g_originalSendEvent != nullptr) {
    g_originalSendEvent(self, command, event);
  }
}

void installSendEventSwizzle() {
  if (g_sendEventSwizzled) return;
  Method method = class_getInstanceMethod([NSApp class], @selector(sendEvent:));
  if (method == nullptr) return;
  g_originalSendEvent = reinterpret_cast<void (*)(id, SEL, NSEvent*)>(
      method_getImplementation(method));
  method_setImplementation(method, reinterpret_cast<IMP>(sproutSendEvent));
  g_sendEventSwizzled = true;
}

void removeSendEventSwizzle() {
  if (!g_sendEventSwizzled) return;
  Method method = class_getInstanceMethod([NSApp class], @selector(sendEvent:));
  if (method != nullptr && g_originalSendEvent != nullptr) {
    method_setImplementation(method,
                             reinterpret_cast<IMP>(g_originalSendEvent));
  }
  g_sendEventSwizzled = false;
  g_originalSendEvent = nullptr;
}

// WKWebView is a plain NSView inside a docked SWELL window, so clicking a text
// field does not automatically move first-responder status to it. Intercept the
// mouse-down before WebKit handles it and make the webview (or its text-input
// subview) the key window's first responder; WebKit then focuses the clicked
// input normally.
void installWebFocusMonitor() {
  if (g_clickMonitor == nil) {
    g_clickMonitor =
        [[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown
                                               handler:^NSEvent*(NSEvent* event) {
          bool inside = false;
          if (g_webview) {
            NSView* view = static_cast<NSView*>(g_webview->getViewHandle());
            NSWindow* window = [view window];
            NSView* content = [window contentView];
            if (view != nil && window != nil && content != nil &&
                [event window] == window) {
              NSPoint point =
                  [content convertPoint:[event locationInWindow] fromView:nil];
              NSView* hit = [content hitTest:point];
              if (hit != nil && (hit == view || [hit isDescendantOf:view])) {
                inside = true;
                if (![window isKeyWindow]) [window makeKeyWindow];
                // Give first-responder status to the deepest view under the
                // click (WebKit's content view). That is the view that
                // implements text input, so keystrokes are handled by WebKit.
                NSView* focusView = hit;
                while (focusView != nil && focusView != view &&
                       ![focusView acceptsFirstResponder]) {
                  focusView = [focusView superview];
                }
                if (focusView == nil || ![focusView acceptsFirstResponder]) {
                  focusView = view;
                }
                if (g_webviewFocusView != focusView) {
                  [g_webviewFocusView release];
                  g_webviewFocusView = [focusView retain];
                }
                [window makeFirstResponder:focusView];
              }
            }
          }
          // A click outside the webview hands keyboard focus back to REAPER.
          g_webviewHasFocus = inside;
          return event;
        }] retain];
  }

  installSendEventSwizzle();
}

void removeWebFocusMonitor() {
  if (g_clickMonitor != nil) {
    [NSEvent removeMonitor:g_clickMonitor];
    [g_clickMonitor release];
    g_clickMonitor = nil;
  }
  removeSendEventSwizzle();
  g_webviewHasFocus = false;
  [g_webviewFocusView release];
  g_webviewFocusView = nil;
}
#endif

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
          if (request == "bankState") {
            return sprout::web_actions::bankState(track);
          }
          if (request == "updateBank") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing bank payload.");
            }
            return sprout::web_actions::updateBank(track, args[1]);
          }
          if (request == "runtimeProfileState") {
            return sprout::web_actions::runtimeProfileState();
          }
          if (request == "selectRuntimeProfile") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing profile payload.");
            }
            return sprout::web_actions::selectRuntimeProfile(args[1]);
          }
          if (request == "chooseRuntimeProfileFile") {
            return sprout::web_actions::chooseRuntimeProfileFile();
          }
          if (request == "exportBanksState") {
            return sprout::web_actions::exportBanksState();
          }
          if (request == "chooseExportDestination") {
            return sprout::web_actions::chooseExportDestination();
          }
          if (request == "runExportBanks") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing export payload.");
            }
            return sprout::web_actions::runExportBanks(args[1]);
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
          if (request == "providerFxState") {
            return sprout::web_actions::providerFxState(track);
          }
          if (request == "addProviderFx") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing provider FX payload.");
            }
            return sprout::web_actions::addProviderFx(track, args[1]);
          }
          if (request == "updateProviderFx") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing provider FX payload.");
            }
            return sprout::web_actions::updateProviderFx(track, args[1]);
          }
          if (request == "removeProviderFx") {
            if (args.size() < 2) {
              return choc::value::createObject({}, "ok", false, "error",
                                               "Missing provider FX payload.");
            }
            return sprout::web_actions::removeProviderFx(track, args[1]);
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
#ifdef __APPLE__
  installWebFocusMonitor();
#endif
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
    case WM_SETFOCUS:
      focusWorkspace();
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
#ifdef __APPLE__
      removeWebFocusMonitor();
#endif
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
    focusWorkspace();
    logWindow(host, "docked (DockWindowAddEx)");
    return SproutShowResult::DockedWithEx;
  }

  if (host.dockWindowAdd != nullptr) {
    host.dockWindowAdd(g_window, "Sprout", 0, true);
    ShowWindow(g_window, SW_SHOW);
    if (host.dockWindowActivate != nullptr) host.dockWindowActivate(g_window);
    resizeWorkspace(g_window);
    SetTimer(g_window, kResizeTimer, 50, nullptr);
    focusWorkspace();
    logWindow(host, "docked (DockWindowAdd)");
    return SproutShowResult::DockedWithLegacy;
  }

  return SproutShowResult::NoDockApi;
}
