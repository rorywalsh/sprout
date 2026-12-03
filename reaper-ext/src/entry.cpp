#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "authoring.h"
#include "capabilities.h"
#include "export_reaper.h"
#include "inspector.h"
#include "preview.h"
#include "preview/plan.h"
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
int g_render_bank_command = 0;
int g_export_banks_command = 0;
int g_preview_start_command = 0;
int g_preview_stop_command = 0;
int g_preview_jump_command = 0;
int g_preview_scatter_command = 0;
int g_bank_properties_command = 0;
int g_bank_fx_command = 0;
int g_playlist_properties_command = 0;
int g_scatter_properties_command = 0;
SproutUiHost g_host{};

int previewToggleState(int command) {
  if (command != g_preview_start_command) return -1;
  return sprout::preview::isActive() ? 1 : 0;
}

void refreshPreviewToggle() {
  if (RefreshToolbar != nullptr) RefreshToolbar(g_preview_start_command);
}

void previewTimerTick() {
  if (sprout::preview::timerTick()) refreshPreviewToggle();
}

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
  if (ShowConsoleMsg != nullptr) ShowConsoleMsg(text);
}

constexpr int kTransportPlayStop = 40044;
constexpr int kTransportPlay = 1007;
bool g_handlingTransport = false;

/**
 * Keyboard-only hook: Space normally runs Transport: Play/Stop. While a Sprout
 * event is selected, start preview from a stopped transport instead, and stop
 * the preview from the same shortcut while it is active.
 */
bool actionHook(KbdSectionInfo* section, int command, int val, int val2, int relmode,
                HWND hwnd) {
  (void)section;
  (void)val;
  (void)val2;
  (void)relmode;
  (void)hwnd;

  if (g_handlingTransport) return false;
  if (command != kTransportPlayStop && command != kTransportPlay) return false;

  const int playState = GetPlayState != nullptr ? GetPlayState() : 0;
  const sprout::preview::TransportCommandAction action =
      sprout::preview::transportCommandAction(sprout::preview::isActive(), playState);

  if (action == sprout::preview::TransportCommandAction::StopPreview) {
    g_handlingTransport = true;
    const sprout::preview::PreviewResult result = sprout::preview::stop();
    g_handlingTransport = false;
    logLine((result.message + "\n").c_str());
    if (GetPlayState != nullptr && (GetPlayState() & 1) != 0 &&
        Main_OnCommand != nullptr) {
      Main_OnCommand(1016, 0);  // Transport: Stop
    }
    refreshPreviewToggle();
    return true;
  }

  if (action == sprout::preview::TransportCommandAction::StartPreview) {
    g_handlingTransport = true;
    const sprout::preview::PreviewResult result = sprout::preview::start();
    g_handlingTransport = false;
    if (!result.ok) return false;
    logLine((result.message + "\n").c_str());
    refreshPreviewToggle();
    return true;
  }

  return false;
}

void logResult(const sprout::authoring::CreationResult& result) {
  logLine((result.message + "\n").c_str());
}

void inspectLayout() {
  logLine(sprout::describeProjectTracks().c_str());
  const std::string text = sprout::layout::describeLayout(sprout::detectReaperLayout());
  logLine(text.c_str());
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
        {&g_playlist_properties_command, "Sprout: Playlist properties..."});
  }
  if (sprout::inspector::isScatterLayer(track)) {
    items.push_back({&g_scatter_properties_command, "Sprout: Scatter properties..."});
  }
  if (sprout::inspector::isInsideEvent(track)) {
    if (sprout::preview::isActive()) {
      items.push_back({&g_preview_stop_command, "Sprout: Stop preview"});
    } else {
      items.push_back({&g_preview_start_command, "Sprout: Preview event"});
    }
  }

  if (sprout::inspector::isBank(track)) {
    items.push_back({&g_bank_properties_command, "Sprout: Bank properties..."});
  }
  if (sprout::inspector::isBankFxHost(track)) {
    items.push_back({&g_bank_fx_command, "Sprout: Bank FX..."});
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

  const MenuItem items[] = {
      {&g_show_command, "Sprout: Show browser"},
      {&g_inspect_command, "Sprout: Inspect layout"},
      {&g_create_bank_command, "Sprout: Create bank"},
      {&g_bank_properties_command, "Sprout: Bank properties..."},
      {&g_bank_fx_command, "Sprout: Bank FX..."},
      {&g_create_action_command, "Sprout: Create action event"},
      {&g_create_timeline_command, "Sprout: Create timeline event"},
      {&g_assign_segment_command, "Sprout: Assign selected region as segment"},
      {&g_toggle_loop_command, "Sprout: Toggle segment loop"},
      {&g_set_start_command, "Sprout: Set start segment"},
      {&g_clear_segment_command, "Sprout: Clear segment"},
      {&g_prepare_ids_command, "Sprout: Prepare stable IDs"},
      {&g_playlist_properties_command, "Sprout: Playlist properties..."},
      {&g_scatter_properties_command, "Sprout: Scatter properties..."},
      {&g_render_bank_command, "Sprout: Render bank to staging"},
      {&g_export_banks_command, "Sprout: Export banks..."},
      {&g_preview_start_command, "Sprout: Preview event"},
      {&g_preview_stop_command, "Sprout: Stop preview"},
      {&g_preview_jump_command, "Sprout: Preview jump to region"},
      {&g_preview_scatter_command, "Sprout: Preview scatter settings..."},
  };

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

  if (command == g_render_bank_command) {
    const sprout::exporter::StagingResult result =
        sprout::exporter::renderSelectedBankToStaging();
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_export_banks_command) {
    const sprout::exporter::ExportResult result =
        sprout::exporter::exportBanksInteractive();
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_preview_start_command) {
    const sprout::preview::PreviewResult result = sprout::preview::start();
    logLine((result.message + "\n").c_str());
    refreshPreviewToggle();
    return 1;
  }

  if (command == g_preview_stop_command) {
    const sprout::preview::PreviewResult result = sprout::preview::stop();
    logLine((result.message + "\n").c_str());
    refreshPreviewToggle();
    return 1;
  }

  if (command == g_preview_jump_command) {
    const sprout::preview::PreviewResult result = sprout::preview::jump();
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_preview_scatter_command) {
    const sprout::preview::PreviewResult result =
        sprout::preview::scatterSettings();
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_bank_properties_command) {
    MediaTrack* track = sprout::inspector::activeTrack();
    if (track != nullptr && SetOnlyTrackSelected != nullptr) SetOnlyTrackSelected(track);
    const sprout::inspector::Result result = sprout::inspector::editBank(track);
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_bank_fx_command) {
    MediaTrack* track = sprout::inspector::activeTrack();
    if (track != nullptr && SetOnlyTrackSelected != nullptr) SetOnlyTrackSelected(track);
    const sprout::inspector::Result result = sprout::inspector::editBankFx(track);
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_playlist_properties_command) {
    MediaTrack* track = sprout::inspector::activeTrack();
    if (track != nullptr && SetOnlyTrackSelected != nullptr) SetOnlyTrackSelected(track);
    const sprout::inspector::Result result = sprout::inspector::editPlaylist(track);
    logLine((result.message + "\n").c_str());
    return 1;
  }

  if (command == g_scatter_properties_command) {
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
  static gaccel_register_t render_bank_accelerator{};
  static gaccel_register_t export_banks_accelerator{};
  static gaccel_register_t preview_start_accelerator{};
  static gaccel_register_t preview_stop_accelerator{};
  static gaccel_register_t preview_jump_accelerator{};
  static gaccel_register_t preview_scatter_accelerator{};
  static gaccel_register_t bank_properties_accelerator{};
  static gaccel_register_t bank_fx_accelerator{};
  static gaccel_register_t playlist_properties_accelerator{};
  static gaccel_register_t scatter_properties_accelerator{};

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
  registerAction("SPROUT_RENDER_BANK", "Sprout: Render bank to staging",
                 &g_render_bank_command, &render_bank_accelerator);
  registerAction("SPROUT_EXPORT_BANKS", "Sprout: Export banks...",
                 &g_export_banks_command, &export_banks_accelerator);
  registerAction("SPROUT_PREVIEW_START", "Sprout: Preview event",
                 &g_preview_start_command, &preview_start_accelerator);
  registerAction("SPROUT_PREVIEW_STOP", "Sprout: Stop preview",
                 &g_preview_stop_command, &preview_stop_accelerator);
  registerAction("SPROUT_PREVIEW_JUMP", "Sprout: Preview jump to region",
                 &g_preview_jump_command, &preview_jump_accelerator);
  registerAction("SPROUT_PREVIEW_SCATTER", "Sprout: Preview scatter settings...",
                 &g_preview_scatter_command, &preview_scatter_accelerator);
  registerAction("SPROUT_BANK_PROPERTIES", "Sprout: Bank properties...",
                 &g_bank_properties_command, &bank_properties_accelerator);
  registerAction("SPROUT_BANK_FX", "Sprout: Bank FX...", &g_bank_fx_command,
                 &bank_fx_accelerator);
  registerAction("SPROUT_PLAYLIST_PROPERTIES", "Sprout: Playlist properties...",
                 &g_playlist_properties_command, &playlist_properties_accelerator);
  registerAction("SPROUT_SCATTER_PROPERTIES", "Sprout: Scatter properties...",
                 &g_scatter_properties_command, &scatter_properties_accelerator);

  g_reaper->Register("toggleaction", reinterpret_cast<void*>(previewToggleState));
  g_reaper->Register("hookcommand", reinterpret_cast<void*>(commandHook));
  g_reaper->Register("hookcommand2", reinterpret_cast<void*>(actionHook));
}
}  // namespace

extern "C" REAPER_PLUGIN_DLL_EXPORT int REAPER_PLUGIN_ENTRYPOINT(
    REAPER_PLUGIN_HINSTANCE instance, reaper_plugin_info_t* rec) {
  (void)instance;

  if (rec == nullptr) {
    if (g_reaper != nullptr) {
      g_reaper->Register("-timer", reinterpret_cast<void*>(previewTimerTick));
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
  g_host = {
      rec->hwnd_main,
      reinterpret_cast<SproutDockWindowAddEx>(rec->GetFunc("DockWindowAddEx")),
      reinterpret_cast<SproutDockWindowAdd>(rec->GetFunc("DockWindowAdd")),
      reinterpret_cast<SproutDockWindowActivate>(rec->GetFunc("DockWindowActivate")),
      logLine,
  };

  registerActions();
  rec->Register("hookcustommenu", reinterpret_cast<void*>(menuHook));
  rec->Register("timer", reinterpret_cast<void*>(previewTimerTick));

  if (AddExtensionsMainMenu != nullptr) AddExtensionsMainMenu();

  char message[1120];
  std::snprintf(message, sizeof(message),
                "Sprout native %s (%s, %s): extensions menu %s, dock window %s, "
                "actions show=%d inspect=%d bank=%d action=%d timeline=%d "
                "segment=%d loop=%d start=%d clear=%d prepare=%d render=%d "
                "export=%d preview=%d/%d/%d/scatter=%d/bankprop=%d/bankfx=%d/"
                "playlist=%d/scatterprop=%d, region API %s.\n",
                kVersion, sproutPlatformName(), sproutArchName(),
                AddExtensionsMainMenu != nullptr ? "available" : "missing",
                (g_host.dockWindowAddEx != nullptr || g_host.dockWindowAdd != nullptr)
                    ? "available"
                    : "missing",
                g_show_command, g_inspect_command, g_create_bank_command,
                g_create_action_command, g_create_timeline_command,
                g_assign_segment_command, g_toggle_loop_command, g_set_start_command,
                g_clear_segment_command, g_prepare_ids_command, g_render_bank_command,
                g_export_banks_command, g_preview_start_command,
                g_preview_stop_command, g_preview_jump_command,
                g_preview_scatter_command, g_bank_properties_command,
                g_bank_fx_command, g_playlist_properties_command,
                g_scatter_properties_command,
                sprout::regions::available() ? "available" : "missing");
  logLine(message);

  return 1;
}
