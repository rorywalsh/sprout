#include <cstdio>
#include <cstring>

#include "capabilities.h"
#include "reaper_api.h"
#include "reaper_layout.h"
#include "ui.h"

namespace {
constexpr const char* kVersion = "0.1.0-t066";

reaper_plugin_info_t* g_reaper = nullptr;
int g_show_command = 0;
int g_inspect_command = 0;
SproutUiHost g_host{};

bool menuHasCommand(HMENU menu, int command) {
  const int count = GetMenuItemCount(menu);
  for (int index = 0; index < count; index += 1) {
    MENUITEMINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = MIIM_ID;
    if (GetMenuItemInfo(menu, index, TRUE, &info) &&
        static_cast<int>(info.wID) == command) {
      return true;
    }
  }
  return false;
}

void logLine(const char* text) {
  if (ShowConsoleMsg != nullptr) ShowConsoleMsg(text);
}

void inspectLayout() {
  logLine(sprout::describeProjectTracks().c_str());
  const std::string text = sprout::layout::describeLayout(sprout::detectReaperLayout());
  logLine(text.c_str());
}

void menuHook(const char* menu_id, void* menu, int flag) {
  (void)flag;
  if (menu == nullptr || menu_id == nullptr) return;
  if (std::strcmp(menu_id, "Main extensions") != 0) return;

  HMENU handle = static_cast<HMENU>(menu);
  const bool had_show = menuHasCommand(handle, g_show_command);
  const bool had_inspect = menuHasCommand(handle, g_inspect_command);

  if (!had_show) {
    InsertMenu(handle, 0, MF_BYPOSITION | MF_STRING, g_show_command, "Sprout browser");
  }
  if (!had_inspect) {
    InsertMenu(handle, had_show ? 1 : 0, MF_BYPOSITION | MF_STRING, g_inspect_command,
               "Sprout: Inspect layout");
  }

  if (flag == 0 && (!had_show || !had_inspect)) {
    logLine("Sprout: extensions menu populated.\n");
  }
}

int commandHook(int command, int flag) {
  (void)flag;

  if (command == g_show_command) {
    switch (sproutShowBrowser(g_host)) {
      case SproutShowResult::DockedWithEx:
        logLine("Sprout: browser docked (DockWindowAddEx).\n");
        break;
      case SproutShowResult::DockedWithLegacy:
        logLine("Sprout: browser docked (DockWindowAdd).\n");
        break;
      case SproutShowResult::NoWindow:
        logLine("Sprout: could not create the browser window.\n");
        break;
      case SproutShowResult::NoDockApi:
        logLine("Sprout: this REAPER build has no dockable window API.\n");
        break;
    }
    return 1;
  }

  if (command == g_inspect_command) {
    inspectLayout();
    return 1;
  }

  return 0;
}

void registerActions() {
  g_show_command = g_reaper->Register("command_id", const_cast<char*>("SPROUT_SHOW_BROWSER"));
  g_inspect_command = g_reaper->Register("command_id", const_cast<char*>("SPROUT_INSPECT_LAYOUT"));

  static gaccel_register_t show_accelerator{};
  show_accelerator.accel.cmd = static_cast<WORD>(g_show_command);
  show_accelerator.desc = "Sprout: Show browser";

  static gaccel_register_t inspect_accelerator{};
  inspect_accelerator.accel.cmd = static_cast<WORD>(g_inspect_command);
  inspect_accelerator.desc = "Sprout: Inspect layout";

  g_reaper->Register("gaccel", &show_accelerator);
  g_reaper->Register("gaccel", &inspect_accelerator);
  g_reaper->Register("hookcommand", reinterpret_cast<void*>(commandHook));
}
}  // namespace

extern "C" REAPER_PLUGIN_DLL_EXPORT int REAPER_PLUGIN_ENTRYPOINT(
    REAPER_PLUGIN_HINSTANCE instance, reaper_plugin_info_t* rec) {
  (void)instance;

  if (rec == nullptr) {
    g_reaper = nullptr;
    return 0;
  }

  if (rec->caller_version < 0x200) return 0;
  if (REAPERAPI_LoadAPI(rec->GetFunc) != 0) return 0;

  g_reaper = rec;
  g_host = {
      rec->hwnd_main,
      reinterpret_cast<SproutDockWindowAddEx>(rec->GetFunc("DockWindowAddEx")),
      reinterpret_cast<SproutDockWindowAdd>(rec->GetFunc("DockWindowAdd")),
      reinterpret_cast<SproutDockWindowActivate>(rec->GetFunc("DockWindowActivate")),
      logLine,
  };

  registerActions();
  rec->Register("hookcustommenu", reinterpret_cast<void*>(menuHook));

  if (AddExtensionsMainMenu != nullptr) AddExtensionsMainMenu();

  char message[320];
  std::snprintf(message, sizeof(message),
                "Sprout native %s (%s, %s): extensions menu %s, dock window %s, "
                "actions show=%d inspect=%d.\n",
                kVersion, sproutPlatformName(), sproutArchName(),
                AddExtensionsMainMenu != nullptr ? "available" : "missing",
                (g_host.dockWindowAddEx != nullptr || g_host.dockWindowAdd != nullptr)
                    ? "available"
                    : "missing",
                g_show_command, g_inspect_command);
  logLine(message);

  return 1;
}
