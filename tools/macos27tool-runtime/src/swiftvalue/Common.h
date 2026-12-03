#pragma once
#include "Prefix.h"
#include <stdbool.h>
#include <stdint.h>
struct mach_header;
/* Resolve containing Mach-O header without dladdr()'s linear symbol-table scan. */
const struct mach_header *m27_sv_image_header(const void *addr);
bool m27_sv_is_native_addr(uint64_t addr);
/* Experiment only: trusted initialized compiler metadata, matching case/field
 * schemas, Copyable values and native-compatible live references/String are
 * caller contracts. This proves selected enum storage/ownership classes; it
 * does not establish those contracts from arbitrary bytes or metadata. */
int common_leaf_value(const void *type, const void *value);
/* -1: no byte-XI Optional proof; 1: outer none; 0: payload must be walked.
 * Recognizing none never reads its inactive payload or certifies a live one. */
int common_byte_optional_case(const void *type, const void *value);
/* Exact ObjCRetainableBox metadata, not weak/foreign/existential storage. */
int common_objc_reference_type(const void *type);
int common_objc_reference_value(const void *type, const void *value);
/* swift_reflectionMirror_recursiveCount, recursiveChildOffset and
 * recursiveChildMetadata (Swift calling convention, the same arguments)
 * remembered per metadata (Recipe.c); NULL where the runtime lacks them.
 * The child's field_info carries no name. */
void *reflect_count_fn(void);
void *reflect_offset_fn(void);
void *reflect_field_fn(void);
/* The most stored fields of a struct or tuple the walk reads through reflection. */
enum { M27_SV_FIELD_LIMIT = 256 };
