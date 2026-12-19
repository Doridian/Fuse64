// What rtc_web.ts (an emcc --js-library) uses of Emscripten's library and
// runtime: declarations only.  Each one a library function uses is in its
// __deps too, so emcc links it in.

/* a library: its functions (NAME, NAME__deps, NAME__sig) and $-prefixed
   objects, merged into the generated JavaScript */
declare function addToLibrary(lib: Record<string, unknown>): void;

/* the program's memory (wasm32: pointers are numbers) */
declare const HEAPU8: Uint8Array<ArrayBuffer>;
declare function UTF8ToString(ptr: number): string;
declare function stringToNewUTF8(s: string): number;
declare function _malloc(size: number): number;
declare function _free(ptr: number): void;
/* a C function pointer's function, from the table: what
   makeDynCall(SIG, PTR)'s macro expands to on wasm32 without DYNCALLS (the
   arguments i32s, as numbers); emcc adds it to the __deps of a function
   that calls it */
declare function getWasmTableEntry(ptr: number): (...args: number[]) => unknown;
