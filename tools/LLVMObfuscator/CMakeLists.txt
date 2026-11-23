cmake_minimum_required(VERSION 3.20)

project(RpcLLVMObfuscator LANGUAGES CXX)

find_package(LLVM REQUIRED CONFIG)

if(NOT LLVM_VERSION_MAJOR EQUAL 22)
  message(FATAL_ERROR "RpcLLVMObfuscator requires LLVM 22, found ${LLVM_PACKAGE_VERSION}")
endif()

# LLVMExports.cmake records the DIA SDK path from the machine that built LLVM.
# Resolve it against the active Visual Studio installation when that LLVM build
# is moved to another machine or upgraded in place.
if(WIN32 AND TARGET LLVMDebugInfoPDB AND DEFINED ENV{VSINSTALLDIR})
  file(TO_CMAKE_PATH "$ENV{VSINSTALLDIR}" RpcVsInstallDir)
  set(RpcDiaGuids "${RpcVsInstallDir}/DIA SDK/lib/amd64/diaguids.lib")
  if(EXISTS "${RpcDiaGuids}")
    get_target_property(RpcPdbLibraries LLVMDebugInfoPDB INTERFACE_LINK_LIBRARIES)
    if(RpcPdbLibraries)
      list(TRANSFORM RpcPdbLibraries REPLACE ".*/diaguids\\.lib$" "${RpcDiaGuids}")
      set_target_properties(LLVMDebugInfoPDB PROPERTIES
        INTERFACE_LINK_LIBRARIES "${RpcPdbLibraries}"
      )
    endif()
  endif()
endif()

add_library(RpcLLVMObfuscator MODULE
  Obfuscator.cpp
)

target_compile_features(RpcLLVMObfuscator PRIVATE cxx_std_17)
target_include_directories(RpcLLVMObfuscator SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS})
target_compile_definitions(RpcLLVMObfuscator PRIVATE ${LLVM_DEFINITIONS})

if(MSVC)
  target_compile_options(RpcLLVMObfuscator PRIVATE /EHs-c- /GR- /W4)
  target_compile_definitions(RpcLLVMObfuscator PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# The Windows LLVM build ships static C++ libraries. Linking the pass pipeline
# and transform libraries into the plugin keeps the plugin self-contained.
target_link_libraries(RpcLLVMObfuscator PRIVATE
  LLVMAnalysis
  LLVMCore
  LLVMSupport
  LLVMTransformUtils
)

set_target_properties(RpcLLVMObfuscator PROPERTIES
  PREFIX ""
  OUTPUT_NAME "RpcLLVMObfuscator"
  SUFFIX ".dll"
)

if(WIN32)
  target_link_options(RpcLLVMObfuscator PRIVATE "/EXPORT:llvmGetPassPluginInfo")
endif()
