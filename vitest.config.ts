import { fileURLToPath } from 'node:url'

import { defineConfig } from 'vitest/config'

export default defineConfig({
  resolve: {
    // Run tests against source, not the built dist output.
    alias: {
      '@sprout/core': fileURLToPath(new URL('./packages/core/src/index.ts', import.meta.url)),
      '@sprout/player': fileURLToPath(new URL('./packages/player/src/index.ts', import.meta.url)),
      '@sprout/validator': fileURLToPath(
        new URL('./packages/validator/src/index.ts', import.meta.url),
      ),
    },
  },
  test: {
    environment: 'node',
    include: [
      'packages/*/src/**/*.test.ts',
      'conformance/*/src/**/*.test.ts',
      'tools/*/src/**/*.test.ts',
    ],
  },
})
