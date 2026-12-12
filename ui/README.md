# Sprout shared UI assets (T113)

This directory is the single source of truth for the pages embedded in the
REAPER extension and the Sprout Player plugin.

| File | Purpose |
| :--- | :--- |
| `workspace.html` | REAPER authoring workspace (events, groups, layers, FX, parameters, profiles, export). |
| `player.html` | Sprout Player webview: transport, segments, variation pools, runtime parameter sliders and log. |
| `sprout.css` | Design tokens and shared page baseline. Also the source of the REAPER track-colour mirror. |
| `host.js` | Host bridge abstraction: `SproutHost.request/command` for the extension, `send/onMessage` for the plugin. |
| `components.js` | Small host-agnostic DOM helpers (`SproutUI.appendLog`, `formatNumber`, `createButton`). |

Both builds inline these files so the extension dylib and plugin bundle remain
self-contained. The placeholders are:

```html
/*__SPROUT_SHARED_CSS__*/
/*__SPROUT_HOST_JS__*/
/*__SPROUT_UI_JS__*/
```

The extension reads them in `reaper-ext/CMakeLists.txt`; the plugin reads them
in `preview/src/CMakeLists.txt`. Edit the file here, not the generated pages.

Pages must not call `sproutRequest`, `sproutCommand`, `sendMessageFromUI` or
`hostMessageCallback` directly. Use `SproutHost` so the same page works in
either host (or standalone, where the calls report unavailable).
