#pragma once

// 正常构建由 CMake 的 project(VERSION) 注入。保留旧宏和单文件编译时的回退。
#ifndef SOLEVIEW_VERSION
#ifdef QUIKVIEW_VERSION
#define SOLEVIEW_VERSION QUIKVIEW_VERSION
#else
#define SOLEVIEW_VERSION "0.0.0"
#endif
#endif
