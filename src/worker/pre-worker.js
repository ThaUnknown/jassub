// @ts-nocheck
// very cursed patches/fixes for emscripten

// MINIMAL_RUNTIME assigns _scriptName in a worker, but with EXPORT_ES6 it does not declare it, and a module throws on that
var _scriptName

// Publish the heap for the renderers, which run outside the module scope
updateMemoryViews = (o => () => {
  o()
  self.HEAPU8RAW = HEAPU8
  self.HEAPU32RAW = HEAPU32
})(updateMemoryViews)

out = moduleArg.__out || out
// err = moduleArg.__err || err
// emscripten doesnt support conditional loading of wasm modules out of the box
// so we hack around it by passing the url and simd support via the worker name
// hopefully not bad?
if (!self.name.startsWith('em-pthread')) {
  const OriginalWorker = globalThis.Worker
  globalThis.Worker = class extends OriginalWorker {
    // emscripten starts the pthreads from a fixed file name, a bundler or a custom URL can rename this file,
    // so worker.ts passes the URL that it loaded this file from
    constructor(scriptURL, options = {}) {
      super(moduleArg.__workerUrl || scriptURL, {
        ...options,
        name: 'em-pthread-' + moduleArg.__url
      })
    }
  }
}
