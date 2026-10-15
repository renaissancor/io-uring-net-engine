#include "worker_engine.h"

#include "detail/thread_role.h"
#include "worker_ctl.h"

#include "check.h"
#include "runtime/thread.h"

namespace app {

worker_engine& worker_engine::instance() noexcept {
    // Guard runs BEFORE the static thread_local body is referenced. If a
    // non-worker thread (supervisor, test, db) reaches this, we trap
    // before construction — no engine body gets allocated on the wrong
    // thread. See doc/detail/thread_role.md.
    LNX_CHECK(detail::tls_role == detail::thread_role::worker);

    static thread_local worker_engine inst;   // ctor runs on first call per thread
    return inst;
}

worker_engine::worker_engine() noexcept {
    // Phase 2 skeleton: no SoA mmap, no io_uring_queue_init. Those land
    // here when sessions/rooms are first wired.
}

worker_engine::~worker_engine() noexcept = default;

void worker_engine::attach(worker_ctl* h) noexcept {
    LNX_CHECK(_ctl == nullptr);   // no double-attach
    LNX_CHECK(h       != nullptr);   // no null-attach
    _ctl = h;
}

void worker_engine::run_loop() noexcept {
    LNX_CHECK(_ctl != nullptr);   // attach() must have happened

    // Phase 1 — running: empty tick (skeleton has no I/O / sessions yet).
    // Bumps heartbeat each iteration so a future watchdog can observe
    // liveness. Yields instead of busy-polling. The data path replaces the
    // body with the io_uring loop of doc/10 § 8; the wait is decided in
    // doc/10 § 9 (stage B § 3: bounded wait plus an eventfd).
    while (_ctl->base._state->load_acquire()
           == static_cast<i32>(state::running)) {
        _ctl->base._heartbeat_seq->fetch_add(1);
        lnx::this_thread::yield();
    }

    // Phase 2 — draining: nothing in-flight at skeleton level (the mesh
    // edges are wired but nothing posts to them yet). Real drain logic
    // lands with the data path (doc/10 § 4, invariant 7).

    // Phase 3 — publish stopped. ONLY this thread writes stopped, per
    // worker-lifecycle protocol.
    _ctl->base._state->store_release(static_cast<i32>(state::stopped));
}

}  // namespace app
