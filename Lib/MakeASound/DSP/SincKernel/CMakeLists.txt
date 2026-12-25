# A target in a folder of its own, because esimd_force_optimization changes the
# whole folder's flags under MSVC.
add_library(MakeASoundSincKernel STATIC)

esimd_target_kernel_sources(MakeASoundSincKernel SincKernelBody.cpp)

target_link_libraries(MakeASoundSincKernel PRIVATE ESIMD)
makeasound_library_settings(MakeASoundSincKernel)
esimd_force_optimization(MakeASoundSincKernel)
