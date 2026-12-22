#ifndef SPY_STR_H
#define SPY_STR_H

#include "spy.h"
#include "spy/complex.h"
#include "spy/gc.h"
#include "spy/unsafe.h"
#include <stddef.h>
#include <string.h>

/* === String layout ===

   spy_StrObject contains length, hash and a ptr to utf8 data.

   spy_str_alloc allocates spy_StrObject AND the data buffer in a single
   allocation. So the memory layout for "foo" is more or less this (assuming 32 bit
   WASM):

   ADDR     3          length
   ADDR+4   ...        hash
   ADDR+8   ADDR+12    utf8
   ADDR+12  'f'
   ADDR+13  'o'
   ADDR+14  'o'

   Note that "co-allocation" is just an optimization, not a requirement.

   --- Sealing ---

   spy_str_alloc returns an "unsealed" string: the user code never saw it and the
   internal buffer can be modified.  After you fill the utf8 buffer you must call
   spy_str_seal EXACTLY ONCE: the object then behaves as an immutable `str`. A seal of
   an already sealed object is an error, and so is using the content of an unsealed
   object. Use spy_str_seal_if_needed for the idempotent version.

   Debug builds actively check that you don't call methods on an unsealed
   string. Release builds don't.

   The `hash` field doubles as a seal marker:

   -1      unsealed: the object is still being built, its content may change
   0       sealed, hash not computed yet
   other   sealed, hash computed and cached
*/

typedef struct {
    size_t length;
    int32_t hash;
    spy_gc_ptr_u8 utf8;
} spy_StrObject;

// Convenience macros for accessing the utf8 buffer.
#define spy_StrObject_UTF8(s) ((s)->utf8.p)
#define spy_StrObject_CHARS(s) ((const char *)spy_StrObject_UTF8(s))

/* Debug-only seal checks. No-ops in release. */
#ifdef SPY_DEBUG
#  define SPY_STR_ASSERT_SEALED(s)                                                     \
      do {                                                                             \
          if ((s)->hash == -1)                                                         \
              spy_panic("PanicError", "string is not sealed", __FILE__, __LINE__);     \
      } while (0)
#  define SPY_STR_ASSERT_UNSEALED(s)                                                   \
      do {                                                                             \
          if ((s)->hash != -1)                                                         \
              spy_panic("PanicError", "string already sealed", __FILE__, __LINE__);    \
      } while (0)
#else
#  define SPY_STR_ASSERT_SEALED(s) ((void)0)
#  define SPY_STR_ASSERT_UNSEALED(s) ((void)0)
#endif

/* gc_ptr[_str::StrObject] is predeclared here, see also
   cstructwriter.py:emit_PtrType. Make sure that they stay in sync. */
typedef struct spy_unsafe$gc_ptr___str$StrObject {
    spy_StrObject *p;
#ifdef SPY_DEBUG
    ptrdiff_t length;
#endif
} spy_unsafe$gc_ptr___str$StrObject;

SPY_PTR_FUNCTIONS(
    gc_alloc,
    spy_unsafe$gc_ptr___str$StrObject,
    spy_StrObject,
    _Alignof(spy_StrObject)
)
#define spy_unsafe$gc_ptr___str$StrObject$NULL ((spy_unsafe$gc_ptr___str$StrObject){0})

// short alias for manual use
typedef spy_unsafe$gc_ptr___str$StrObject spy_gc_ptr_StrObject;

// Seal a StrObject
static inline void
spy_str_seal(spy_StrObject *s) {
    SPY_STR_ASSERT_UNSEALED(s);
    s->hash = 0;
}
// idempotent
static inline void
spy_str_seal_if_needed(spy_StrObject *s) {
    s->hash = 0;
}

static inline spy_gc_ptr_StrObject
spy_unsafe$_str_to_StrObject$impl(spy_StrObject *s) {
    SPY_STR_ASSERT_SEALED(s);
    return spy_unsafe$gc_ptr___str$StrObject_from_addr(s);
}

static inline spy_StrObject *
spy_unsafe$_StrObject_to_sealed_str$impl(spy_gc_ptr_StrObject p) {
    spy_str_seal_if_needed(p.p);
    return p.p;
}

/* SPY_STR_LITERAL(N, "content") is a struct initializer for spy_StrObject,
   useful for static globals and for-test literals. There are two versions
   depending on whether spy_gc_ptr_u8 carries a length (SPY_DEBUG). */
#ifdef SPY_DEBUG
#  define SPY_STR_LITERAL(N, S)                                                        \
      {                                                                                \
          (N), 0, {                                                                    \
              (uint8_t *)(S), (ptrdiff_t)(N)                                           \
          }                                                                            \
      }
#else
#  define SPY_STR_LITERAL(N, S)                                                        \
      {                                                                                \
          (N), 0, {                                                                    \
              (uint8_t *)(S)                                                           \
          }                                                                            \
      }
#endif

// Layout info exported for str.py.
typedef struct {
    size_t size;
    size_t length_offset;
    size_t hash_offset;
    size_t utf8_offset;
} _spy_StrObject_Layout;

_spy_StrObject_Layout WASM_EXPORT(_spy_StrObject_layout)(void);

static inline spy_StrObject *
spy_str_alloc(size_t length) {
    // allocate a spy_StrObject AND the utf8 buffer as a single allocation
    size_t size = sizeof(spy_StrObject) + length;
    spy_StrObject *res = (spy_StrObject *)spy_GcAlloc(size).p;
    res->length = length;
    res->hash = -1; // unsealed
#ifdef SPY_DEBUG
    res->utf8 = (spy_gc_ptr_u8){(uint8_t *)(res + 1), (ptrdiff_t)length};
#else
    res->utf8 = (spy_gc_ptr_u8){(uint8_t *)(res + 1)};
#endif
    return res;
}

static inline spy_gc_ptr_StrObject
spy_unsafe$_alloc_StrObject$impl(int32_t length) {
    return spy_unsafe$gc_ptr___str$StrObject_from_addr(spy_str_alloc((size_t)length));
}

static inline bool
spy_str_eq(spy_StrObject *a, spy_StrObject *b) {
    SPY_STR_ASSERT_SEALED(a);
    SPY_STR_ASSERT_SEALED(b);
    if (a->length != b->length)
        return false;
    return memcmp(spy_StrObject_UTF8(a), spy_StrObject_UTF8(b), a->length) == 0;
}

static inline bool
spy_str_ne(spy_StrObject *a, spy_StrObject *b) {
    return !spy_str_eq(a, b);
}

static inline int32_t
spy_str_hash(spy_StrObject *s) {
    int32_t h = s->hash;
    // NOTE: we cannot use SPY_STR_ASSERT_UNSEALED because we want to do the check also
    // in release mode; spy_str_alloc sets hash == -1, we don't want to mistake it for
    // "hash already computed".
    //
    // The assumption is that the extra check here is cheap enough to keep. If it turns
    // out to be too costly, the solution is to modify spy_str_alloc to set hash=0 in
    // SPY_RELEASE mode.
    if (h == -1)
        spy_panic("PanicError", "string is not sealed", __FILE__, __LINE__);
    if (h != 0)
        return h;
    // FNV-1a hash
    uint32_t x = 2166136261u;
    for (size_t i = 0; i < s->length; i++) {
        x ^= (uint8_t)spy_StrObject_UTF8(s)[i];
        x *= 16777619u;
    }
    int32_t result = (int32_t)x;
    if (result == -1)
        result = -2;
    if (result == 0)
        result = 1;
    s->hash = result;
    return result;
}

#define spy_operator$str_eq spy_str_eq
#define spy_operator$str_ne spy_str_ne
#define spy_operator$str_to_complex128 spy_str_to_complex128
#define spy_builtins$str$__str__ spy_str_identity

static inline spy_StrObject *
spy_str_identity(spy_StrObject *s) {
    return s;
}
#define spy_builtins$hash_str spy_str_hash

// __str__ methods of common builtin types
spy_StrObject *spy_builtins$i32$__str__(int32_t x);

spy_StrObject *spy_builtins$i8$__str__(int8_t x);

spy_StrObject *spy_builtins$u8$__str__(uint8_t x);

spy_StrObject *spy_builtins$u32$__str__(uint32_t x);

spy_StrObject *spy_builtins$i64$__str__(int64_t x);

spy_StrObject *spy_builtins$u64$__str__(uint64_t x);

spy_StrObject *WASM_EXPORT(spy_f64_to_str)(double x);
#define spy_builtins$f64$__str__ spy_f64_to_str

spy_StrObject *WASM_EXPORT(spy_f32_to_str)(float x);
#define spy_builtins$f32$__str__ spy_f32_to_str

spy_StrObject *spy_builtins$bool$__str__(bool x);

// for the numeric types, __repr__ is the same as __str__
#define spy_builtins$i32$__repr__ spy_builtins$i32$__str__
#define spy_builtins$i8$__repr__ spy_builtins$i8$__str__
#define spy_builtins$u8$__repr__ spy_builtins$u8$__str__
#define spy_builtins$u32$__repr__ spy_builtins$u32$__str__
#define spy_builtins$i64$__repr__ spy_builtins$i64$__str__
#define spy_builtins$u64$__repr__ spy_builtins$u64$__str__
#define spy_builtins$f64$__repr__ spy_builtins$f64$__str__
#define spy_builtins$f32$__repr__ spy_builtins$f32$__str__
#define spy_builtins$bool$__repr__ spy_builtins$bool$__str__

// str -> numeric conversion operators
int32_t spy_operator$str_to_i32(spy_StrObject *s);

uint32_t spy_operator$str_to_u32(spy_StrObject *s);

int8_t spy_operator$str_to_i8(spy_StrObject *s);

uint8_t spy_operator$str_to_u8(spy_StrObject *s);

int64_t spy_operator$str_to_i64(spy_StrObject *s);

uint64_t spy_operator$str_to_u64(spy_StrObject *s);

spy_Complex128 WASM_EXPORT(spy_str_to_complex128)(spy_StrObject *s);

#endif /* SPY_STR_H */
