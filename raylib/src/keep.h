#pragma once
// KEEP: a global or static that survives a reload in `make dev`. It does nothing in normal builds.
//
//     KEEP static Camera3D camera;
//
// Everything else starts over on each save, because main() runs again. An assignment in main()
// runs again too, so give a KEEP variable its first value where you declare it.
// If the set of KEEP variables changes size, they all start over too. After reordering them or
// changing their types, restart `make dev`: their bytes are copied as they are.
#ifdef HOT_RELOAD
#define KEEP __attribute__((section("keep")))
#else
#define KEEP
#endif
