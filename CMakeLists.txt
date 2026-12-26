cmake_minimum_required(VERSION 3.22)
project(Exciting VERSION 1.0.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
# Runtime estático: el usuario no necesita instalar redistribuibles.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(VST3_SDK_DIR "" CACHE PATH "Ruta a un vst3sdk ya clonado (opcional)")
if(NOT VST3_SDK_DIR)
  include(FetchContent)
  FetchContent_Declare(vst3sdk GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
    GIT_TAG 3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96 GIT_SUBMODULES base pluginterfaces public.sdk SOURCE_SUBDIR none)
  FetchContent_MakeAvailable(vst3sdk)
  set(VST3_SDK_DIR ${vst3sdk_SOURCE_DIR})
endif()

set(GEN ${CMAKE_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${GEN})
set(OUT ${GEN})
include(cmake/font.cmake)

set(S ${VST3_SDK_DIR})
add_library(Exciting MODULE src/plugin.cpp src/editor.cpp
  ${S}/pluginterfaces/base/funknown.cpp ${S}/pluginterfaces/base/coreiids.cpp
  ${S}/pluginterfaces/base/ustring.cpp ${S}/pluginterfaces/base/conststringtable.cpp
  ${S}/base/source/fobject.cpp ${S}/base/source/fstring.cpp ${S}/base/source/fdebug.cpp
  ${S}/base/source/fbuffer.cpp ${S}/base/source/updatehandler.cpp ${S}/base/source/baseiids.cpp
  ${S}/base/source/fstreamer.cpp ${S}/base/thread/source/flock.cpp
  ${S}/public.sdk/source/common/commoniids.cpp ${S}/public.sdk/source/vst/vstcomponentbase.cpp ${S}/public.sdk/source/common/pluginview.cpp ${S}/public.sdk/source/common/commonstringconvert.cpp
  ${S}/public.sdk/source/main/dllmain.cpp ${S}/public.sdk/source/main/pluginfactory.cpp
  ${S}/public.sdk/source/main/moduleinit.cpp
  ${S}/public.sdk/source/vst/vstsinglecomponenteffect.cpp ${S}/public.sdk/source/vst/vstparameters.cpp
  ${S}/public.sdk/source/vst/vstbus.cpp ${S}/public.sdk/source/vst/vstinitiids.cpp
  ${S}/public.sdk/source/vst/utility/stringconvert.cpp)
target_include_directories(Exciting PRIVATE ${S} ${GEN} src)
target_compile_definitions(Exciting PRIVATE UNICODE _UNICODE NOMINMAX $<IF:$<CONFIG:Debug>,DEVELOPMENT=1,RELEASE=1 NDEBUG>)
target_link_libraries(Exciting PRIVATE gdiplus ole32 user32 gdi32)
if(MSVC)
  target_compile_options(Exciting PRIVATE /utf-8 /O2)
else()
  target_link_options(Exciting PRIVATE -static -static-libgcc -static-libstdc++ -s)
  target_compile_options(Exciting PRIVATE -O2)
endif()
# Paquete VST3 estándar: Exciting.vst3/Contents/x86_64-win/Exciting.vst3
set(BUNDLE ${CMAKE_BINARY_DIR}/out/Exciting.vst3/Contents/x86_64-win)
set_target_properties(Exciting PROPERTIES PREFIX "" SUFFIX ".vst3"
  LIBRARY_OUTPUT_DIRECTORY "$<1:${BUNDLE}>" RUNTIME_OUTPUT_DIRECTORY "$<1:${BUNDLE}>")

enable_testing()
add_executable(dsp_test test/dsp_test.cpp)
if(MSVC)
  target_compile_definitions(dsp_test PRIVATE _USE_MATH_DEFINES)
  target_compile_options(dsp_test PRIVATE /utf-8)
else()
  target_link_options(dsp_test PRIVATE -static)
endif()
add_test(NAME dsp COMMAND dsp_test)
