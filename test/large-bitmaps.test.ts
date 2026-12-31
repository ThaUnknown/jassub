import { afterEach, expect, test } from 'vitest'

import JASSUB from '../src/jassub.ts'

import { LATO } from './support/fonts.ts'
import { EMPTY_ASS } from './support/harness.ts'

const WIDTH = 1920
const HEIGHT = 1080

let jassub: JASSUB | undefined

afterEach(async () => {
  await jassub?.destroy()
  jassub = undefined
})

async function createRenderer (text: string) {
  const canvas = document.createElement('canvas')
  canvas.width = WIDTH
  canvas.height = HEIGHT
  // the render size is the size of the element on the page
  canvas.style.cssText = `position: absolute; width: ${WIDTH}px; height: ${HEIGHT}px`
  document.body.append(canvas)
  const subContent = EMPTY_ASS.replace('[V4+ Styles]', 'PlayResX: 1280\nPlayResY: 720\n\n[V4+ Styles]') +
    `Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,${text}\n`
  jassub = new JASSUB({ canvas, subContent, fonts: [LATO], defaultFont: 'Lato', queryFonts: false })
  await jassub.ready
  await jassub.manualRender({ mediaTime: 0, width: WIDTH, height: HEIGHT, expectedDisplayTime: 0 })
  return jassub.renderer as any
}

test('a drawing with a bitmap above 2 GB still covers the frame', async () => {
  // The shape is about 140 000 x 80 000 pixels, libass can not allocate all of it.
  const renderer = await createRenderer('{\\an7\\pos(0,0)\\bord0\\shad0\\p1\\fscx1000\\fscy1000}m -5000 -3000 l 5000 -3000 5000 3000 -5000 3000')
  const { data } = await renderer._drawCapture(0.5)

  let opaque = 0
  for (let i = 3; i < data.length; i += 4) if (data[i] === 255) opaque++
  expect(opaque).toBe(WIDTH * HEIGHT)
})

test('text that turns towards the camera does not fill the WASM heap', async () => {
  const renderer = await createRenderer('{\\an5\\t(\\fry360)}This text is rotating around the Y axis\\N{\\r\\t(\\frz720)}This text rotates {\\t(\\frx360)}and this one even more')
  // The size of a letter depends on the exact angle, so use small steps.
  for (let time = 0.5; time < 2; time += 1 / 120) await renderer._draw(time, false)

  const readHeap = await new renderer._malloc.constructor('return self.HEAPU8RAW.length')
  const megabytes = await readHeap() / 2 ** 20
  // Complete letters need about 750 MB here, their visible parts need about 200 MB.
  expect(megabytes).toBeLessThan(512)
})
