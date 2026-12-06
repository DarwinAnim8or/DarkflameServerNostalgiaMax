# Standalone 32-bit build (the server itself is x64, cop.dll / LUModelPrep.dll are x86):
#   cmake -S tools/UgcConverter -B build-ugcconv -A Win32
#   cmake --build build-ugcconv --config Release
# Copy the resulting UgcConverter.exe next to MasterServer.exe (or set ugc_converter_exe in masterconfig.ini).
# On Linux, build it with a MinGW i686 toolchain and run it under Wine (ugc_converter_wrapper=wine).
cmake_minimum_required(VERSION 3.14)
project(UgcConverter CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(UgcConverter main.cpp)
if(MSVC)
	# Static CRT so the helper needs nothing but the client's own DLLs.
	set_property(TARGET UgcConverter PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
	target_compile_definitions(UgcConverter PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
