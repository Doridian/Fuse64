/*
 * Force-included into the N64 side's C (CMakeLists.txt: the game's C but
 * the overlays', gmalloc, port/src, port/libaudio, the asm data): its
 * variables go to two sections of their own, fuse64rd (initialized) and
 * fuse64rb (zero), function-scope statics too, so that the soft reset
 * (port/src/reset.c) can put them back as they were at startup: what the
 * N64's boot gives them again after the NMI (boot_code's and main_code's
 * data loaded again, their bss cleared).  The overlays' own sections
 * (port_ovl_section.h) are reset from their table.
 *
 * ELF: fuse64rd and fuse64rb, whose bounds are the linker's __start_ and
 * __stop_ names.  Mach-O, whose sections go in a segment: __DATA's f64rd
 * and f64rb, bounded by the linker's section$start$ and section$end$
 * names.  PE (lld's), whose linker gives neither: .f64rd$m and .f64rb$m,
 * which it puts in .f64rd and .f64rb between port/src/reset.c's markers
 * in $a and $z (grouped sections, sorted by what follows the $).
 * WebAssembly has no `#pragma clang section` (CMakeLists.txt compiles each
 * file through a wrapper there, its variables in fuse64r), and the
 * scattered layout keeps its per-variable sections (lld shuffles them):
 * there is no soft reset in that one (docs/PORT.md, "The reset button").
 * A file that holds the host's own bookkeeping defines
 * PORT_NO_RESET_SECTION.
 */
#ifndef PORT_RESET_SECTION_H
#define PORT_RESET_SECTION_H

#if !defined(__EMSCRIPTEN__) && !defined(PORT_SCATTER_LAYOUT) && !defined(PORT_NO_RESET_SECTION)
#if defined(__ELF__)
#pragma clang section data = "fuse64rd" bss = "fuse64rb"
#elif defined(__APPLE__)
#pragma clang section data = "__DATA,f64rd" bss = "__DATA,f64rb"
#elif defined(_WIN32)
#pragma clang section data = ".f64rd$m" bss = ".f64rb$m"
#endif
#endif

#endif
