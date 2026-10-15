// tests/worker_ctl_skeleton_test.cpp
//
// Phase 2 skeleton smoke test: worker_ctl spawns a worker thread,
// the worker constructs worker_engine via TLS Meyers, attaches, runs
// an empty tick loop until request_stop, drains, publishes stopped,
// and joins clean.
//
// Verifies the lifecycle described in doc/thread_ctl.md and doc/worker_ctl.md:
//   - role-token install in trampoline (gates worker_engine::instance())
//   - lifecycle (starting → running → draining → stopped)
//   - kernel_tid published before state==running, observable post-running
//   - request_stop idempotence
//   - clean join (CI runs this suite under TSan; no ASan job builds it)
//
// Every case uses worker id 0. Ids are ROSTER INDICES (roster.h), not free
// labels — worker_ctl traps on id >= k_worker_count because such a worker does
// not exist in this binary's roster. Each TEST_CASE owns its own worker_ctl in
// its own scope, so they never need distinct ids.

#include "config.h"
#include "mesh.h"
#include "thread_ctl.h"
#include "worker_ctl.h"
#include "runtime/thread.h"
#include "types.h"

#include <catch2/catch_test_macros.hpp>

namespace {

// worker_ctl::start() traps on an unwired mesh edge. These cases exercise
// lifecycle only and never post a frame, but the wiring is part of the
// start() contract rather than of the traffic, so every case supplies it.
// 80 KiB of locals per case, which the default 8 MiB stack absorbs; no
// std:: container is reached for, matching the rest of these tests.
struct mesh_edges {
    app::acceptor_to_worker_pipe in{};
    app::worker_to_acceptor_pipe out{};
};

void spin_until_running(app::worker_ctl& w) noexcept {
    while (!w.is_running()) {
        lnx::this_thread::yield();
    }
}

void spin_until_stopped(app::worker_ctl& w) noexcept {
    while (!w.is_stopped()) {
        lnx::this_thread::yield();
    }
}

void spin_until_kernel_tid(app::worker_ctl& w) noexcept {
    // kernel_tid() returns 0 whenever it does not acquire-load running.
    // The ctor default is starting, and the trampoline publishes the tid
    // before it CAS-promotes to running, so a running observation implies
    // a published tid. The spin is a retry, not a known race.
    while (w.kernel_tid() == 0) {
        lnx::this_thread::yield();
    }
}

}  // namespace

TEST_CASE("app: worker_ctl spawns, runs, drains, stops clean",
          "[app][skeleton][worker_ctl]") {
    app::config        cfg{};
    mesh_edges      edges{};
    app::worker_ctl w{0, cfg};
    w.install_pipes(&edges.in, &edges.out);

    REQUIRE(w.id() == 0);
    REQUIRE(w.is_starting());     // ctor default = starting; running is published by trampoline
    REQUIRE_FALSE(w.is_running());

    w.start();
    spin_until_running(w);
    spin_until_kernel_tid(w);

    REQUIRE(w.is_running());
    REQUIRE_FALSE(w.is_draining());
    REQUIRE_FALSE(w.is_stopped());
    REQUIRE(w.kernel_tid() > 0);

    w.request_stop();
    spin_until_stopped(w);

    REQUIRE_FALSE(w.is_running());
    REQUIRE(w.is_stopped());

    w.join();
    SUCCEED();
}

TEST_CASE("app: worker_ctl::request_stop is idempotent",
          "[app][skeleton][worker_ctl]") {
    app::config        cfg{};
    mesh_edges      edges{};
    app::worker_ctl w{0, cfg};
    w.install_pipes(&edges.in, &edges.out);

    w.start();
    spin_until_running(w);

    // Spam request_stop — only the first running→draining CAS succeeds;
    // subsequent calls observe non-running and no-op.
    w.request_stop();
    w.request_stop();
    w.request_stop();

    spin_until_stopped(w);
    w.join();
    SUCCEED();
}

TEST_CASE("app: request_stop on starting ctl transitions to draining; worker short-circuits to stopped",
          "[app][skeleton][worker_ctl]") {
    // Verifies the latent race recorded in
    // design-notes/2026-05-25-handle-engine-split.md: request_stop()
    // arriving BEFORE the trampoline CAS-promotes starting→running must
    // still take effect. The simple CAS(draining, running) silently drops
    // the request when observed == starting; the worker then never sees
    // a stop and spins forever. The fix handles starting→draining as a
    // valid transition.
    app::config        cfg{};
    mesh_edges      edges{};
    app::worker_ctl w{0, cfg};
    w.install_pipes(&edges.in, &edges.out);

    REQUIRE(w.is_starting());

    // Before start() — no worker thread exists yet; state is starting.
    // request_stop() must drive it to draining synchronously.
    w.request_stop();
    REQUIRE(w.is_draining());

    // Now start the worker. The trampoline's CAS(running, starting) fails
    // because state is draining; trampoline observes draining and short-
    // circuits to stopped without entering run_loop.
    w.start();
    spin_until_stopped(w);
    REQUIRE(w.is_stopped());

    w.join();
    SUCCEED();
}
