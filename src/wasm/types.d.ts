// TypeScript bindings for emscripten-generated code.  Automatically generated at compile time.
interface WasmModule {
  _malloc(_0: number): number;
}

type EmbindString = ArrayBuffer|Uint8Array|Uint8ClampedArray|Int8Array|string;
export interface ClassHandle {
  isAliasOf(other: ClassHandle): boolean;
  delete(): void;
  deleteLater(): this;
  isDeleted(): boolean;
  // @ts-ignore - If targeting lower than ESNext, this symbol might not exist.
  [Symbol.dispose](): void;
  clone(): this;
}
export interface JASSUB extends ClassHandle {
  trackColorSpace: number;
  removeTrack(): void;
  quitLibrary(): void;
  reloadFonts(): void;
  disableStyleOverride(): void;
  removeAllEvents(): boolean;
  setLogLevel(_0: number): void;
  resizeCanvas(_0: number, _1: number, _2: number, _3: number): void;
  setMargin(_0: number, _1: number, _2: number, _3: number): void;
  removeEvent(_0: number): boolean;
  removeStyle(_0: number): boolean;
  setMemoryLimits(_0: number, _1: number): void;
  setThreads(_0: number): number;
  pruneEvents(_0: number): boolean;
  configurePrune(_0: number): boolean;
  createTrackMem(_0: EmbindString): boolean;
  processData(_0: EmbindString): boolean;
  processChunk(_0: EmbindString, _1: number, _2: number): boolean;
  addFont(_0: any, _1: number, _2: number): void;
  getEvents(): any;
  getStyles(): any;
  createEvent(_0: any): boolean;
  setEvent(_0: number, _1: any): boolean;
  createStyle(_0: any): boolean;
  setStyle(_0: number, _1: any): boolean;
  rawRender(_0: number, _1: number): any;
  styleOverride(_0: any): void;
  setDefaultFont(_0: any): void;
}

interface EmbindModule {
  JASSUB: {
    new(_0: number, _1: number, _2: any): JASSUB;
  };
}

export type MainModule = WasmModule & EmbindModule;
export default function MainModuleFactory (options?: unknown): Promise<MainModule>;
