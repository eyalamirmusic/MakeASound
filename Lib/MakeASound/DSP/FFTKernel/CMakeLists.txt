# A target in a folder of its own, because esimd_force_optimization changes the
# whole folder's flags under MSVC.
add_library(MakeASoundFFTKernel STATIC FFTKernel.cpp)

esimd_target_kernel_sources(MakeASoundFFTKernel FFTKernelBody.cpp)

target_link_libraries(MakeASoundFFTKernel PRIVATE ESIMD)
makeasound_library_settings(MakeASoundFFTKernel)
esimd_force_optimization(MakeASoundFFTKernel)
