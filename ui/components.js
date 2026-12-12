/*
 * Sprout shared DOM helpers (T113).
 *
 * Small, host-agnostic pieces used by both the workspace and the player page.
 * Page-specific rendering stays in the page so this file does not grow into a
 * second framework.
 */
const SproutUI = (() => {
  function appendLog(element, text, options = {}) {
    if (!element || !text) return
    const line = document.createElement('div')
    line.textContent = text
    if (options.prepend) {
      element.prepend(line)
    } else {
      element.appendChild(line)
    }
    element.scrollTop = element.scrollHeight
  }

  function formatNumber(value, digits = 3) {
    const number = Number(value)
    return Number.isFinite(number) ? number.toFixed(digits) : String(value)
  }

  function createButton(label, className, onClick) {
    const button = document.createElement('button')
    button.type = 'button'
    button.textContent = label
    if (className) button.className = className
    if (onClick) button.addEventListener('click', onClick)
    return button
  }

  return { appendLog, formatNumber, createButton }
})()
