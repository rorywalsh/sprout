// Minimal static server for the player demo. Serves the repository root so bundles
// under conformance/fixtures are reachable without a bundler.
//
//   pnpm demo
import { createServer } from 'node:http'
import { readFile } from 'node:fs/promises'
import { extname, resolve, sep } from 'node:path'

const root = resolve(process.cwd())
const port = Number(process.env.PORT ?? 5173)

const MIME = {
  '.css': 'text/css; charset=utf-8',
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.map': 'application/json; charset=utf-8',
  '.flac': 'audio/flac',
  '.mp3': 'audio/mpeg',
  '.ogg': 'audio/ogg',
  '.opus': 'audio/ogg',
  '.wav': 'audio/wav',
}

const server = createServer(async (request, response) => {
  try {
    const url = new URL(request.url ?? '/', `http://${request.headers.host ?? 'localhost'}`)
    let pathname = decodeURIComponent(url.pathname)

    // Redirect so the page's base URL is its real location; relative imports
    // such as ../dist/index.js would otherwise resolve against the root.
    if (pathname === '/') {
      response.writeHead(302, { location: `/packages/player/demo/index.html${url.search}` }).end()
      return
    }

    const file = resolve(root, `.${pathname}`)
    if (file !== root && !file.startsWith(`${root}${sep}`)) {
      response.writeHead(403).end('Forbidden')
      return
    }

    const body = await readFile(file)
    response.writeHead(200, {
      'content-type': MIME[extname(file).toLowerCase()] ?? 'application/octet-stream',
      'cache-control': 'no-store',
    })
    response.end(body)
  } catch {
    response.writeHead(404, { 'content-type': 'text/plain; charset=utf-8' }).end('Not found')
  }
})

server.listen(port, () => {
  console.log(`Sprout player demo: http://localhost:${port}/`)
  console.log('Bundles are served from conformance/fixtures/. Press Ctrl+C to stop.')
})
