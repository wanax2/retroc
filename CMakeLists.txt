cmake_minimum_required(VERSION 3.10)
project(RetroC CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
  add_compile_options(/W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options(-Wall -Wno-unused-parameter -Wno-sign-compare)
endif()
add_executable(rcc src/main.cpp src/util.cpp src/pp.cpp src/types.cpp src/parse.cpp
               src/gen86.cpp src/asm_inline.cpp src/link86.cpp src/rt86.cpp
               src/gen64.cpp src/linkpe.cpp src/tasm.cpp src/tasm_expr.cpp src/tasm_dir.cpp src/tasm_ins.cpp src/omf.cpp src/dbginfo.cpp)
add_executable(rcide src/ide/main.cpp src/ide/app.cpp src/ide/build.cpp src/ide/dialogs.cpp src/ide/windows.cpp
               src/ide/editor.cpp src/ide/widgets.cpp src/ide/tui.cpp src/ide/helptext.cpp
               src/ide/cpu86.cpp src/ide/dosemu.cpp src/ide/debuginfo.cpp src/ide/debugger.cpp src/ide/debugui.cpp src/ide/wintarget.cpp)
add_executable(rlib src/rlib.cpp src/omf.cpp src/util.cpp)
