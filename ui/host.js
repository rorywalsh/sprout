/*
 * Sprout shared host bridge (T113).
 *
 * Embedded pages run in two places:
 *   - the REAPER extension's choc WebView, which exposes sproutRequest /
 *     sproutCommand bindings;
 *   - the Sprout Player plugin's webview, which exposes sendMessageFromUI and
 *     calls the global hostMessageCallback for host -> page messages.
 *
 * Keeping the detection here means page code never branches on the host and
 * never names a provider or handler directly. Detection is done per call
 * because the plugin injects sendMessageFromUI asynchronously.
 */
const SproutHost = (() => {
  function detectKind() {
    if (typeof window === 'undefined') return 'standalone'
    if (typeof window.sproutRequest === 'function') return 'extension'
    if (typeof window.sendMessageFromUI === 'function') return 'plugin'
    return 'standalone'
  }

  async function request(name, payload) {
    if (typeof window === 'undefined' || typeof window.sproutRequest !== 'function') {
      return { ok: false, error: 'Sprout host is not ready' }
    }
    let result = await window.sproutRequest(name, payload)
    if (typeof result === 'string') {
      try {
        result = JSON.parse(result)
      } catch {
        /* leave the raw string for the caller */
      }
    }
    return result
  }

  function command(name) {
    if (typeof window === 'undefined' || typeof window.sproutCommand !== 'function') {
      return false
    }
    window.sproutCommand(name)
    return true
  }

  function send(message) {
    if (typeof window === 'undefined' || typeof window.sendMessageFromUI !== 'function') {
      return false
    }
    window.sendMessageFromUI(message)
    return true
  }

  function onMessage(handler) {
    if (typeof window === 'undefined') return false
    window.hostMessageCallback = handler
    return true
  }

  return {
    get kind() {
      return detectKind()
    },
    request,
    command,
    send,
    onMessage,
  }
})()
