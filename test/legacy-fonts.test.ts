import { beforeAll, describe, expect, test } from 'vitest'

import { ARIAL, LATO } from './support/fonts.ts'
import { createModern, diff, EMPTY_ASS } from './support/harness.ts'

// Old CJK fonts have no Unicode cmap, libass uses the iconv in JASSUB.cpp for them.
// The same glyphs with a Unicode cmap must give the same frame.
const ENCODINGS = [
  { name: 'Shift-JIS', id: 2, label: 'shift_jis', text: '日本語表示能力' },
  { name: 'GBK', id: 3, label: 'gbk', text: '中文字幕表示' },
  { name: 'Big5', id: 4, label: 'big5', text: '中文字幕' },
  { name: 'Korean', id: 5, label: 'euc-kr', text: '한국어자막漢字' }
]
const UNICODE = 1

// "A" in Arial, each test character shows a different letter
const FIRST_GLYPH = 36

// No glyph names, FreeType would make a Unicode cmap from them
const TABLES = ['OS/2', 'cvt ', 'fpgm', 'glyf', 'head', 'hhea', 'hmtx', 'loca', 'maxp', 'prep']

let arial: DataView<ArrayBuffer>

beforeAll(async () => {
  arial = new DataView(await (await fetch(ARIAL)).arrayBuffer())
})

function uint16s (...values: number[]) {
  const view = new DataView(new ArrayBuffer(values.length * 2))
  values.forEach((value, i) => view.setUint16(i * 2, value))
  return new Uint8Array(view.buffer)
}

// Format 4
function cmapTable (encoding: number, codes: number[]) {
  const segments = codes.map((code, i) => ({ code, glyph: FIRST_GLYPH + i })).sort((a, b) => a.code - b.code)
  segments.push({ code: 0xFFFF, glyph: 0 })
  const count = segments.length
  const power = Math.floor(Math.log2(count))
  const range = 2 ** (power + 1)
  const ends = segments.map(({ code }) => code)
  return uint16s(
    0, 1, 3, encoding, 0, 12,
    4, 16 + count * 8, 0, count * 2, range, power, count * 2 - range,
    ...ends, 0, ...ends, ...segments.map(({ code, glyph }) => glyph - code), ...ends.map(() => 0)
  )
}

function nameTable (family: string) {
  const characters = Array.from(family, c => c.charCodeAt(0))
  const records = [1, 4, 6].flatMap(id => [3, 1, 0x409, id, characters.length * 2, 0])
  return uint16s(0, 3, 6 + records.length * 2, ...records, ...characters)
}

function makeFont (family: string, encoding: number, codes: number[]) {
  const tables: Array<[string, Uint8Array]> = [
    ['cmap', cmapTable(encoding, codes)],
    ['name', nameTable(family)],
    ['post', uint16s(3, ...new Array<number>(15).fill(0))]
  ]
  for (let i = 0; i < arial.getUint16(4); i++) {
    const record = 12 + i * 16
    const tag = String.fromCharCode(...new Uint8Array(arial.buffer, record, 4))
    if (TABLES.includes(tag)) tables.push([tag, new Uint8Array(arial.buffer, arial.getUint32(record + 8), arial.getUint32(record + 12))])
  }
  tables.sort(([a], [b]) => a < b ? -1 : 1)

  const headerSize = 12 + tables.length * 16
  const font = new Uint8Array(tables.reduce((size, [, body]) => size + Math.ceil(body.length / 4) * 4, headerSize))
  const view = new DataView(font.buffer)
  view.setUint32(0, 0x00010000)
  view.setUint16(4, tables.length)
  let offset = headerSize
  tables.forEach(([tag, body], i) => {
    const record = 12 + i * 16
    font.set(Array.from(tag, c => c.charCodeAt(0)), record)
    view.setUint32(record + 8, offset)
    view.setUint32(record + 12, body.length)
    font.set(body, offset)
    offset += Math.ceil(body.length / 4) * 4
  })
  return URL.createObjectURL(new Blob([font]))
}

function encode (label: string, character: string) {
  const decoder = new TextDecoder(label)
  for (let lead = 0x81; lead < 0xFF; lead++) {
    for (let trail = 0x40; trail < 0xFF; trail++) {
      if (decoder.decode(Uint8Array.of(lead, trail)) === character) return lead << 8 | trail
    }
  }
  throw new Error(`${label} has no ${character}`)
}

async function renderText (family: string, font: string, text: string) {
  const renderer = await createModern(EMPTY_ASS + `Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,{\\fn${family}}${text}\n`, { fonts: [LATO, font] })
  try {
    return await renderer.captureAt(2)
  } finally {
    await renderer.destroy()
    URL.revokeObjectURL(font)
  }
}

describe('fonts without a Unicode cmap', () => {
  for (const { name, id, label, text } of ENCODINGS) {
    test(name, async () => {
      const characters = [...text, ...'ABC']
      const unicodeCodes = characters.map(c => c.charCodeAt(0))
      const legacyCodes = characters.map(c => c < '\x80' ? c.charCodeAt(0) : encode(label, c))

      const expected = await renderText('Unicode Test', makeFont('Unicode Test', UNICODE, unicodeCodes), text + 'ABC')
      const actual = await renderText('Legacy Test', makeFont('Legacy Test', id, legacyCodes), text + 'ABC')
      const missing = await renderText('Unicode Test', makeFont('Unicode Test', UNICODE, [0x20]), text + 'ABC')

      expect(diff(expected, missing, 0).maxDelta, 'the reference shows the text').toBeGreaterThan(0)
      expect(diff(expected, actual, 0).maxDelta).toBe(0)
    })
  }
})
