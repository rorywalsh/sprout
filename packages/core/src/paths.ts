/**
 * Bundle paths are relative, forward-slash only, lowercase, and may not escape the
 * bundle root (spec.md BANK-1, BANK-6). These helpers are platform-neutral so the
 * runtime and the validator agree.
 */
const BUNDLE_PATH = /^[a-z0-9._-]+(\/[a-z0-9._-]+)*$/

/** True when `value` is a legal bundle-relative audio path. */
export function isBundleRelativePath(value: string): boolean {
  if (!BUNDLE_PATH.test(value)) return false
  if (value.startsWith('/')) return false
  return !value.split('/').includes('..')
}

/** Escape one JSON Pointer segment (RFC 6901). */
export function escapeJsonPointerSegment(segment: string | number): string {
  return String(segment).replace(/~/g, '~0').replace(/\//g, '~1')
}

/** Build a JSON Pointer from path segments; the document root is the empty string. */
export function toJsonPointer(segments: ReadonlyArray<string | number>): string {
  if (segments.length === 0) return ''
  return `/${segments.map(escapeJsonPointerSegment).join('/')}`
}
