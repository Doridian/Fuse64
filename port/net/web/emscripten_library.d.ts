// What the emcc --js-libraries (rtc_web.ts; port/host/web's audio_web.ts
// and host_web.ts) use of Emscripten's library and runtime: declarations
// only.  Each one a library function uses is in its __deps too, so emcc
// links it in (HEAPU8 and HEAP16 are the runtime's own).

/* a library: its functions (NAME, NAME__deps, NAME__sig, NAME__async) and $-prefixed
   objects, merged into the generated JavaScript */
declare function addToLibrary(lib: Record<string, unknown>): void;

/* the program's memory (wasm32: pointers are numbers) */
declare const HEAPU8: Uint8Array<ArrayBuffer>;
declare function UTF8ToString(ptr: number): string;
declare function stringToNewUTF8(s: string): number;
declare function _malloc(size: number): number;
declare function _free(ptr: number): void;
declare const HEAP16: Int16Array<ArrayBuffer>;
/* a C function pointer called ($dynCall in __deps): its signature (the
   return's letter, then the arguments': v void, i i32, d f64...), the
   pointer and the arguments; the public form of emcc's makeDynCall macro */
declare function dynCall(sig: string, ptr: number, args?: number[]): unknown;
