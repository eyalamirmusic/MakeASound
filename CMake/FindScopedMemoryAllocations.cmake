# Test-only dependency, with one deliberate exception. AllocationsChecker is an
# INTERFACE target whose sources are compiled into whatever links it, interposing
# malloc/new for that binary — so it belongs to the test executables, and to
# MakeASoundValidator (and the tools built on it), which links it INTERFACE so the
# interposers land in the validator's executable, never in its archive. It must
# never reach the other libraries or the apps.
#
# The interposition needs dlsym(RTLD_NEXT, ...), which Windows lacks: there the
# package forces SCOPED_ALLOCATIONS_TEST off and is an API-only stub. The test
# suites that need it are left out of the build elsewhere (see
# Tests/CMakeLists.txt); the validator links the stub and reports at run time
# that it cannot watch the heap (Validator/AllocationCheck.h).
#
# To point at a local checkout instead of fetching, configure with
# -DCPM_ScopedMemoryAllocations_SOURCE="Path_To_ScopedMemoryAllocations".

include(CPM)

CPMAddPackage("gh:eyalamirmusic/ScopedMemoryAllocations#main")
