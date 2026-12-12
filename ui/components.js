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

  function renderBrand(container, title, subtitle) {
    if (!container) return
    container.innerHTML = `
      <div class="brand">
        <svg class="brand-mark" viewBox="0 0 32 32" fill="none" stroke="currentColor"
             stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
          <path d="M16 28V14" />
          <path d="M16 14C16 9 12 5 7 5c0 5 4 9 9 9Z" />
          <path d="M16 18c0-4 3-7 7-7 0 4-3 7-7 7Z" />
        </svg>
        <div>
          <h1></h1>
          <div class="subtitle"></div>
        </div>
      </div>
    `
    container.querySelector('h1').textContent = title
    container.querySelector('.subtitle').textContent = subtitle
  }

  return { appendLog, formatNumber, createButton, renderBrand }
})()
