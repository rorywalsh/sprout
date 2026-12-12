#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "authoring.h"
#include "capabilities.h"
#include "export_reaper.h"
#include "inspector.h"
#include "preview_session.h"
#include "reaper_api.h"
#include "reaper_layout.h"
#include "reaper_regions.h"
#include "ui.h"
#include "version.h"

namespace {
constexpr const char* kVersion = SPROUT_VERSION;

reaper_plugin_info_t* g_reaper = nullptr;
int g_show_command = 0;
int g_inspect_command = 0;
int g_create_bank_command = 0;
int g_create_action_command = 0;
int g_create_timeline_command = 0;
int g_assign_segment_command = 0;
int g_toggle_loop_command = 0;
int g_set_start_command = 0;
int g_clear_segment_command = 0;
int g_prepare_ids_command = 0;
int g_apply_palette_command = 0;
int g_render_bank_command = 0;
int g_export_banks_command = 0;
int g_preview_player_command = 0;
int g_bank_properties_command = 0;
int g_event_properties_command = 0;
int g_bank_fx_command = 0;
int g_extension_fx_command = 0;
int g_playlist_properties_command = 0;
int g_scatter_properties_command = 0;
int g_runtime_params_command = 0;
int g_target_capabilities_command = 0;
SproutUiHost g_host{};

struct MenuItem {
  int* command;
  const char* label;
};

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
  if (ShowConsoleMsg == nullptr || text == nullptr) return;
  // Append without forcing the ReaScript console open. The log is still
  // buffered, and the user can open View -> Console when they want to read it.
  const std::string message = std::string("!SHOW:") + text;
  ShowConsoleMsg(message.c_str());
}

/** Append and make sure the console is visible. For explicit diagnostics only. */
void logLineAndShow(const char* text) {
  if (ShowConsoleMsg == nullptr || text == nullptr) return;
  ShowConsoleMsg(text);
}

void logResult(const sprout::authoring::CreationResult& result) {
  logLine((result.message + "\n").c_str());
}

void inspectLayout() {
  // This command exists to dump layout details, so surface the console.
  logLineAndShow(sprout::describeProjectTracks().c_str());
  const std::string text = sprout::layout::describeLayout(sprout::detectReaperLayout());
  logLineAndShow(text.c_str());
}

void insertMenuItem(HMENU handle, int offset, const MenuItem& item) {
  if (menuHasCommand(handle, *item.command)) return;
  InsertMenu(handle, offset, MF_BYPOSITION | MF_STRING, *item.command, item.label);
}

void populateTrackMenu(HMENU handle) {
  MediaTrack* track = sprout::inspector::trackUnderMouse();
  std::vector<MenuItem> items;

  if (sprout::inspector::isPlaylistLayer(track)) {
    items.push_back(
        {&g_playlist_properties_command, "Sprout: Variation pool..."});
  }
  if (sprout::inspector::isScatterLayer(track)) {
    items.push_back({&g_scatter_properties_command, "Sprout: Scatter properties..."});
  }
  if (sprout::inspector::isInsideEvent(track)) {
    items.push_back(
        {&g_event_properties_command, "Sprout: Event properties..."});
    items.push_back(
        {&g_preview_player_command, "Sprout: Preview in Sprout Player"});
  }
  if (sprout::inspector::isBank(track)) {
    items.push_back({&g_bank_properties_command, "Sprout: Bank properties..."});
  }
  if (sprout::inspector::isBankFxHost(track)) {
    items.push_back({&g_bank_fx_command, "Sprout: Event/Group FX (standard)..."});
    items.push_back({&g_extension_fx_command, "Sprout: Event/Group FX (provider)..."});
  }
  if (sprout::inspector::isRuntimeParameterHost(track)) {
    items.push_back({&g_runtime_params_command,
                     "Sprout: Runtime parameters..."});
  }

  if (items.empty() || menuHasCommand(handle, *items.front().command)) return;

  InsertMenu(handle, 0, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
  int offset = 1;
  for (const MenuItem& item : items) {
    insertMenuItem(handle, offset, item);
    offset += 1;
  }
  InsertMenu(handle, offset, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);

  char name[256] = {};
  if (GetTrackName(track, name, static_cast<int>(sizeof(name)))) {
    logLine((std::string("Sprout: track menu for \"") + name + "\".\n").c_str());
  }
}

void menuHook(const char* menu_id, void* menu, int flag) {
  if (menu == nullptr || menu_id == nullptr) return;

  HMENU handle = static_cast<HMENU>(menu);

  if (std::strcmp(menu_id, "Track control panel context") == 0) {
    if (flag == 1) populateTrackMenu(handle);
    return;
  }

  if (std::strcmp(menu_id, "Main extensions") != 0) return;

  std::vector<MenuItem> items = {
      {&g_show_command, "Sprout: Show browser"},
      {&g_inspect_command, "Sprout: Inspect layout"},
      {&g_bank_properties_command, "Sprout: Bank properties..."},
  };
  if (sprout::inspector::isBankFxHost(sprout::inspector::activeTrack())) {
    items.push_back({&g_bank_fx_command, "Sprout: Event/Group FX (standard)..."});
    items.push_back({&g_extension_fx_command, "Sprout: Event/Group FX (provider)..."});
  }
  const std::vector<MenuItem> remaining = {
      {&g_event_properties_command, "Sprout: Event properties..."},
      {&g_runtime_params_command, "Sprout: Runtime parameters..."},
      {&g_target_capabilities_command, "Sprout: Runtime profile..."},
      {&g_assign_segment_command, "Sprout: Assign selected region as segment"},
      {&g_toggle_loop_command, "Sprout: Toggle segment loop"},
      {&g_set_start_command, "Sprout: Set start segment"},
      {&g_clear_segment_command, "Sprout: Clear segment"},
      {&g_prepare_ids_command, "Sprout: Prepare stable IDs"},
      {&g_apply_palette_command, "Sprout: Apply palette colours"},
      {&g_playlist_properties_command, "Sprout: Variation pool..."},
      {&g_scatter_properties_command, "Sprout: Scatter properties..."},
      {&g_render_bank_command, "Sprout: Render bank to staging"},
      {&g_export_banks_command, "Sprout: Export banks..."},
      {&g_preview_player_command, "Sprout: Preview in Sprout Player"},
  };
  items.insert(items.end(), remaining.begin(), remaining.end());

  int offset = 0;
  bool added = false;

  for (const MenuItem& item : items) {
    if (!menuHasCommand(handle, *item.command)) {
      InsertMenu(handle, offset, MF_BYPOSITION | MF_STRING, *item.command, item.label);
      added = true;
    }
    offset += 1;
  }

  if (flag == 0 && added) logLine("Sprout: extensions menu populated.\n");
}

int commandHook(int command, int flag);

void dispatchWorkspaceCommand(const char* name) {
  int id = 0;
  if (std::strcmp(name, "inspect") == 0) id = g_inspect_command;
  else if (std::strcmp(name, "prepareIds") == 0) id = g_prepare_ids_command;
  else if (std::strcmp(name, "applyPalette") == 0) id = g_apply_palette_command;
  else if (std::strcmp(name, "createBank") == 0) id = g_create_bank_command;
  else if (std::strcmp(name, "createAction") == 0) id = g_create_action_command;
  else if (std::strcmp(name, "createTimeline") == 0) id = g_create_timeline_command;
  else if (std::strcmp(name, "runtimeParameters") == 0) id = g_runtime_params_command;
  else if (std::strcmp(name, "standardFx") == 0) id = g_bank_fx_command;
  else if (std::strcmp(name, "providerFx") == 0) id = g_extension_fx_command;
  else if (std::strcmp(name, "playlist") == 0) id = g_playlist_properties_command;
  else if (std::strcmp(name, "scatter") == 0) id = g_scatter_properties_command;
  else if (std::strcmp(name, "bankProperties") == 0) id = g_bank_properties_command;
  else if (std::strcmp(name, "eventProperties") == 0) id = g_event_properties_command;
  else if (std::strcmp(name, "profile") == 0) id = g_target_capabilities_command;
  else if (std::strcmp(name, "preview") == 0) id = g_preview_player_command;
  else if (std::strcmp(name, "export") == 0) id = g_export_banks_command;
  if (id != 0) commandHook(id, 0);
}

int commandHook(int command, int flag) {
  (void)flag;

  if (command == g_show_command) {
    switch (sproutShowBrowser(g_host, dispatchWorkspaceCommand)) {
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

  if (command == g_create_bank_command) {
    logResult(sprout::authoring::createBank());
    return 1;
  }

  if (command == g_create_action_command) {
    logResult(sprout::authoring::createEvent("action"));
    return 1;
  }

  if (command == g_create_timeline_command) {
    logResult(sprout::authoring::createEvent("timeline"));
    return 1;
  }

  if (command == g_assign_segment_command) {
    logResult(sprout::authoring::assignSegments());
    return 1;
  }

  if (command == g_toggle_loop_command) {
    logResult(sprout::authoring::toggleSegmentLoop());
    return 1;
  }

  if (command == g_set_start_command) {
    logResult(sprout::authoring::setStartSegment());
    return 1;
  }

  if (command == g_clear_segment_command) {
    logResult(sprout::authoring::clearSegments());
    return 1;
  }

  if (command == g_prepare_ids_command) {
    logResult(sprout::authoring::prepareStableIds());
    return 1;
  }

  if (command == g_apply_palette_command) {
    logResult(sprout::authoring::applyPaletteColours());
    return 1;
  }

  if (command == g_render_bank_command) {
    const sprout::exporter::StagingResult result =
        sprout::exporter::renderSelectedBankToStaging();
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_export_banks_command) {
    switch (sproutShowBrowser(g_host, dispatchWorkspaceCommand, "export")) {
      case SproutShowResult::DockedWithEx:
      case SproutShowResult::DockedWithLegacy:
        logLine("Sprout: export opened in the workspace.\n");
        return 1;
      default:
        break;
    }
    const sprout::exporter::ExportResult result =
        sprout::exporter::exportBanksInteractive();
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_preview_player_command) {
    const sprout::preview_session::Result result =
        sprout::preview_session::previewInPlugin();
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_bank_properties_command) {
    switch (sproutShowBrowser(g_host, dispatchWorkspaceCommand, "bank")) {
      case SproutShowResult::DockedWithEx:
      case SproutShowResult::DockedWithLegacy:
        logLine("Sprout: bank properties opened in the workspace.\n");
        return 1;
      default:
        break;
    }
    MediaTrack* track = sprout::inspector::activeTrack();
    if (track != nullptr && SetOnlyTrackSelected != nullptr) SetOnlyTrackSelected(track);
    const sprout::inspector::Result result = sprout::inspector::editBank(track);
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_bank_fx_command) {
#ifdef _WIN32
    switch (sproutShowBrowser(g_host, dispatchWorkspaceCommand, "standardFx")) {
      case SproutShowResult::DockedWithEx:
      case SproutShowResult::DockedWithLegacy:
        logLine("Sprout: standard FX opened in the workspace.\n");
        return 1;
      default:
        break;
    }
#endif
    MediaTrack* track = sprout::inspector::activeTrack();
    if (track != nullptr && SetOnlyTrackSelected != nullptr) SetOnlyTrackSelected(track);
    const sprout::inspector::Result result = sprout::inspector::editBankFx(track);
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_extension_fx_command) {
    switch (sproutShowBrowser(g_host, dispatchWorkspaceCommand, "providerFx")) {
      case SproutShowResult::DockedWithEx:
      case SproutShowResult::DockedWithLegacy:
        logLine("Sprout: provider FX opened in the workspace.\n");
        return 1;
      default:
        break;
    }
    MediaTrack* track = sprout::inspector::activeTrack();
    if (track != nullptr && SetOnlyTrackSelected != nullptr) SetOnlyTrackSelected(track);
    const sprout::inspector::Result result =
        sprout::inspector::editExtensionFx(track);
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_runtime_params_command) {
#ifdef _WIN32
    switch (sproutShowBrowser(g_host, dispatchWorkspaceCommand, "parameters")) {
      case SproutShowResult::DockedWithEx:
      case SproutShowResult::DockedWithLegacy:
        logLine("Sprout: runtime parameters opened in the workspace.\n");
        return 1;
      default:
        break;
    }
#endif
    MediaTrack* track = sprout::inspector::activeTrack();
    if (track != nullptr && SetOnlyTrackSelected != nullptr) SetOnlyTrackSelected(track);
    const sprout::inspector::Result result =
        sprout::inspector::editRuntimeParameters(track);
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_target_capabilities_command) {
    switch (sproutShowBrowser(g_host, dispatchWorkspaceCommand, "profile")) {
      case SproutShowResult::DockedWithEx:
      case SproutShowResult::DockedWithLegacy:
        logLine("Sprout: runtime profile opened in the workspace.\n");
        return 1;
      default:
        break;
    }
    const sprout::exporter::ExportResult result =
        sprout::exporter::setTargetCapabilitiesInteractive();
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_event_properties_command) {
#ifdef _WIN32
    switch (sproutShowBrowser(g_host, dispatchWorkspaceCommand, "event")) {
      case SproutShowResult::DockedWithEx:
      case SproutShowResult::DockedWithLegacy:
        logLine("Sprout: event properties opened in the workspace.\n");
        return 1;
      default:
        break;
    }
#endif
    logLine("Sprout: event properties are available in the workspace.\n");
    return 1;
  }

  if (command == g_playlist_properties_command) {
#ifdef _WIN32
    switch (sproutShowBrowser(g_host, dispatchWorkspaceCommand, "playlist")) {
      case SproutShowResult::DockedWithEx:
      case SproutShowResult::DockedWithLegacy:
        logLine("Sprout: variation pool opened in the workspace.\n");
        return 1;
      default:
        break;
    }
#endif
    MediaTrack* track = sprout::inspector::activeTrack();
    if (track != nullptr && SetOnlyTrackSelected != nullptr) SetOnlyTrackSelected(track);
    const sprout::inspector::Result result = sprout::inspector::editPlaylist(track);
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_scatter_properties_command) {
#ifdef _WIN32
    switch (sproutShowBrowser(g_host, dispatchWorkspaceCommand, "scatter")) {
      case SproutShowResult::DockedWithEx:
      case SproutShowResult::DockedWithLegacy:
        logLine("Sprout: scatter properties opened in the workspace.\n");
        return 1;
      default:
        break;
    }
#endif
    MediaTrack* track = sprout::inspector::activeTrack();
    if (track != nullptr && SetOnlyTrackSelected != nullptr) SetOnlyTrackSelected(track);
    const sprout::inspector::Result result = sprout::inspector::editScatter(track);
    logLine((result.message + "\n").c_str());
    return 1;
  }

  return 0;
}

void registerAction(const char* id, const char* description, int* command,
                    gaccel_register_t* accelerator) {
  *command = g_reaper->Register("command_id", const_cast<char*>(id));
  accelerator->accel.cmd = static_cast<WORD>(*command);
  accelerator->desc = description;
  g_reaper->Register("gaccel", accelerator);
}

void registerActions() {
  static gaccel_register_t show_accelerator{};
  static gaccel_register_t inspect_accelerator{};
  static gaccel_register_t bank_accelerator{};
  static gaccel_register_t action_accelerator{};
  static gaccel_register_t timeline_accelerator{};
  static gaccel_register_t assign_segment_accelerator{};
  static gaccel_register_t toggle_loop_accelerator{};
  static gaccel_register_t set_start_accelerator{};
  static gaccel_register_t clear_segment_accelerator{};
  static gaccel_register_t prepare_ids_accelerator{};
  static gaccel_register_t apply_palette_accelerator{};
  static gaccel_register_t render_bank_accelerator{};
  static gaccel_register_t export_banks_accelerator{};
  static gaccel_register_t preview_player_accelerator{};
  static gaccel_register_t bank_properties_accelerator{};
  static gaccel_register_t event_properties_accelerator{};
  static gaccel_register_t bank_fx_accelerator{};
  static gaccel_register_t extension_fx_accelerator{};
  static gaccel_register_t playlist_properties_accelerator{};
  static gaccel_register_t scatter_properties_accelerator{};
  static gaccel_register_t runtime_params_accelerator{};
  static gaccel_register_t target_capabilities_accelerator{};

  registerAction("SPROUT_SHOW_BROWSER", "Sprout: Show browser", &g_show_command,
                 &show_accelerator);
  registerAction("SPROUT_INSPECT_LAYOUT", "Sprout: Inspect layout", &g_inspect_command,
                 &inspect_accelerator);
  registerAction("SPROUT_CREATE_BANK", "Sprout: Create bank", &g_create_bank_command,
                 &bank_accelerator);
  registerAction("SPROUT_CREATE_ACTION_EVENT", "Sprout: Create action event",
                 &g_create_action_command, &action_accelerator);
  registerAction("SPROUT_CREATE_TIMELINE_EVENT", "Sprout: Create timeline event",
                 &g_create_timeline_command, &timeline_accelerator);
  registerAction("SPROUT_ASSIGN_SEGMENT", "Sprout: Assign selected region as segment",
                 &g_assign_segment_command, &assign_segment_accelerator);
  registerAction("SPROUT_TOGGLE_SEGMENT_LOOP", "Sprout: Toggle segment loop",
                 &g_toggle_loop_command, &toggle_loop_accelerator);
  registerAction("SPROUT_SET_START_SEGMENT", "Sprout: Set start segment",
                 &g_set_start_command, &set_start_accelerator);
  registerAction("SPROUT_CLEAR_SEGMENT", "Sprout: Clear segment",
                 &g_clear_segment_command, &clear_segment_accelerator);
  registerAction("SPROUT_PREPARE_IDS", "Sprout: Prepare stable IDs",
                 &g_prepare_ids_command, &prepare_ids_accelerator);
  registerAction("SPROUT_APPLY_PALETTE", "Sprout: Apply palette colours",
                 &g_apply_palette_command, &apply_palette_accelerator);
  registerAction("SPROUT_RENDER_BANK", "Sprout: Render bank to staging",
                 &g_render_bank_command, &render_bank_accelerator);
  registerAction("SPROUT_EXPORT_BANKS", "Sprout: Export banks...",
                 &g_export_banks_command, &export_banks_accelerator);
  registerAction("SPROUT_PREVIEW_PLAYER", "Sprout: Preview in Sprout Player",
                 &g_preview_player_command, &preview_player_accelerator);
  registerAction("SPROUT_BANK_PROPERTIES", "Sprout: Bank properties...",
                 &g_bank_properties_command, &bank_properties_accelerator);
  registerAction("SPROUT_EVENT_PROPERTIES", "Sprout: Event properties...",
                 &g_event_properties_command, &event_properties_accelerator);
  registerAction("SPROUT_BANK_FX", "Sprout: Event/Group FX (standard)...", &g_bank_fx_command,
                 &bank_fx_accelerator);
  registerAction("SPROUT_EXTENSION_FX", "Sprout: Event/Group FX (provider)...",
                 &g_extension_fx_command, &extension_fx_accelerator);
  registerAction("SPROUT_PLAYLIST_PROPERTIES", "Sprout: Variation pool...",
                 &g_playlist_properties_command, &playlist_properties_accelerator);
  registerAction("SPROUT_SCATTER_PROPERTIES", "Sprout: Scatter properties...",
                 &g_scatter_properties_command, &scatter_properties_accelerator);
  registerAction("SPROUT_RUNTIME_PARAMETERS", "Sprout: Runtime parameters...",
                 &g_runtime_params_command, &runtime_params_accelerator);
  registerAction("SPROUT_EXPORT_TARGET", "Sprout: Runtime profile...",
                 &g_target_capabilities_command,
                 &target_capabilities_accelerator);

  g_reaper->Register("hookcommand", reinterpret_cast<void*>(commandHook));
}
}  // namespace

extern "C" REAPER_PLUGIN_DLL_EXPORT int REAPER_PLUGIN_ENTRYPOINT(
    REAPER_PLUGIN_HINSTANCE instance, reaper_plugin_info_t* rec) {
  (void)instance;

  if (rec == nullptr) {
    if (g_reaper != nullptr) {
      g_reaper->Register(
          "-timer",
          reinterpret_cast<void*>(&sprout::preview_session::liveMixTimer));
      sprout::preview_session::clearLiveMix();
    }
    sprout::regions::load(nullptr);
    g_reaper = nullptr;
    return 0;
  }

  if (rec->caller_version < 0x200) return 0;
  if (REAPERAPI_LoadAPI(rec->GetFunc) != 0) return 0;

  // Optional: absent on older builds (for example 7.48), which fall back to a
  // typed destination path in the export dialog.
  SproutGetUserFileName =
      reinterpret_cast<SproutGetUserFileNameFn>(rec->GetFunc("GetUserFileName"));

  sprout::regions::load(rec);

  g_reaper = rec;
  rec->Register("timer",
                reinterpret_cast<void*>(&sprout::preview_session::liveMixTimer));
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

  char message[1400];
  std::snprintf(message, sizeof(message),
                "Sprout native %s (%s, %s): extensions menu %s, dock window %s, "
                "actions show=%d inspect=%d bank=%d action=%d timeline=%d "
                "segment=%d loop=%d start=%d clear=%d prepare=%d render=%d "
                "export=%d previewplayer=%d bankprop=%d/standardfx=%d/"
                "playlist=%d/scatterprop=%d/providerfx=%d/params=%d/"
                "profile=%d, "
                "region API %s.\n",
                kVersion, sproutPlatformName(), sproutArchName(),
                AddExtensionsMainMenu != nullptr ? "available" : "missing",
                (g_host.dockWindowAddEx != nullptr || g_host.dockWindowAdd != nullptr)
                    ? "available"
                    : "missing",
                g_show_command, g_inspect_command, g_create_bank_command,
                g_create_action_command, g_create_timeline_command,
                g_assign_segment_command, g_toggle_loop_command, g_set_start_command,
                g_clear_segment_command, g_prepare_ids_command, g_render_bank_command,
                g_export_banks_command, g_preview_player_command,
                g_bank_properties_command, g_bank_fx_command,
                g_playlist_properties_command,
                g_scatter_properties_command,
                g_extension_fx_command, g_runtime_params_command,
                g_target_capabilities_command,
                sprout::regions::available() ? "available" : "missing");
  logLine(message);

  return 1;
}
