#ifndef VPM_LAYOUT_PATCH_H
#define VPM_LAYOUT_PATCH_H
#include <stdint.h>
#include <stddef.h>

typedef int (*CompatRead)(uintptr_t, void*, size_t);
typedef int (*CompatWrite)(uintptr_t, const void*, size_t);
typedef struct CompatSite { uint32_t rva; uint8_t size; uint8_t bytes[8]; } CompatSite;
extern const CompatSite compat_sites[12];
/* Read-only retry. Must not overlap a mismatch (1) or a failed write/rollback (2, 3). */
#define COMPAT_NOT_READABLE 4
int compat_layout(CompatRead read, uintptr_t game, int32_t* offset, uint32_t* capacity);
/* All instructions are qualified before any write. The vendor entry point
 * must not run until this returns zero. Failure attempts exact rollback. */
int compat_patch(CompatRead read, CompatWrite write, uintptr_t module, size_t size, int32_t offset);
/* Intentionally refuse MYC initialization before any component side effects. */
int compat_disable_colors(CompatRead read, CompatWrite write, uintptr_t module, size_t size);
#endif
