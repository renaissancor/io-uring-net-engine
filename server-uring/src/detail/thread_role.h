#pragma once
// src/detail/thread_role.h
//
// Per-thread role token used to gate engine_*::instance() against
// accidental construction on non-owning threads. Default value is
// `none`; each role's entry trampoline installs the appropriate
// value as its FIRST line before any TLS singleton is touched.
//
// See doc/detail/thread_role.md and
// design-notes/2026-05-25-handle-engine-split.md for the rationale (the
// role-token guard prevents Meyers `static thread_local` from silently
// constructing a fresh engine body on the wrong thread, e.g. on the
// supervisor).

#include "types.h"

namespace app::detail {

enum class thread_role : i32 {
    none       = 0,   // zero-init on every thread that did not go through a trampoline
    worker     = 1,
    db         = 2,   // deferred out of v1 — see doc/10 § 3 and § 10
    supervisor = 3,
    acceptor   = 4,
};

extern thread_local thread_role tls_role;

}  // namespace app::detail
