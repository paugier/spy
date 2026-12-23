// This is the only part of libspy which depends on the GC. For native targets it
// is NOT part of libspy.a: it is compiled together with each program, so that a
// single libspy.a works with every --gc option. WASM targets support only
// --gc=none, so for them it is included in libspy.a.

#include "spy.h"

void *
spy_libspy_gc_alloc(size_t size) {
    return spy_GcAlloc(size).p;
}
