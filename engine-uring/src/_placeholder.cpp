// Placeholder source file, added so iouring_net could be a STATIC library
// target before any real .cpp existed. It is now redundant: the target also
// compiles src/diagnostic/profiler_scope.cpp and src/memory/packet_pool.cpp.
// It can be removed together with its line in CMakeLists.txt.

namespace { [[maybe_unused]] int iouring_net_placeholder = 0; }
