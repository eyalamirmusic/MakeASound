# Test-only, with one deliberate exception. AllocationsChecker is an INTERFACE
# target whose sources compile into whatever links it, interposing malloc/new for
# that binary: the test executables, and MakeASoundValidator's executables (it
# links it INTERFACE, so the interposers never land in its archive). It must never
# reach the other libraries or the apps.
#
# The interposition needs dlsym(RTLD_NEXT, ...): on Windows the package is an
# API-only stub, the test suites that need it are left out, and the validator
# reports at run time that it cannot watch the heap (Validator/AllocationCheck.h).
include(CPM)

CPMAddPackage("gh:eyalamirmusic/ScopedMemoryAllocations#main")
