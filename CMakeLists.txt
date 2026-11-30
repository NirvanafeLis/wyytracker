cmake_minimum_required(VERSION 3.21)
project(wyytracker VERSION 0.2.0 LANGUAGES C CXX RC)
if(NOT WIN32)
  message(FATAL_ERROR "wyytracker currently requires Windows 10/11 x64")
endif()
set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(WEBVIEW2_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/vendor/WebView2" CACHE PATH "WebView2 SDK folder (include and lib/x64)")
if(NOT EXISTS "${WEBVIEW2_ROOT}/include/WebView2.h")
  message(FATAL_ERROR "Extract Microsoft.Web.WebView2 NuGet SDK into vendor/WebView2 (include and lib/x64). See README.md")
endif()
add_executable(wyytracker WIN32
  client/gui/main.cpp resources/app.rc
  client/core/src/core.c client/core/src/state.c client/core/src/config.c
  client/core/src/event.c client/core/src/logger.c client/core/src/scheduler.c client/core/src/json.c
  client/platforms/windows/netease_bridge.cpp client/platforms/windows/smtc_bridge.cpp
  client/network/src/http.c client/network/src/upload.c
  client/lyrics/src/lrc_parser.c client/lyrics/src/lyrics.c client/lyrics/src/lyrics_provider.c)
target_include_directories(wyytracker PRIVATE client/core/include client/network/include client/lyrics/include client/platforms/windows resources "${WEBVIEW2_ROOT}/include")
target_compile_definitions(wyytracker PRIVATE UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS NOMINMAX)
target_compile_options(wyytracker PRIVATE /utf-8 /W3)
target_link_directories(wyytracker PRIVATE "${WEBVIEW2_ROOT}/lib/x64")
target_link_libraries(wyytracker PRIVATE windowsapp winhttp WebView2Loader.dll shell32 user32 gdi32 uiautomationcore ole32 oleaut32 advapi32 ws2_32 gdiplus)
add_custom_command(TARGET wyytracker POST_BUILD
 COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/web" "$<TARGET_FILE_DIR:wyytracker>/web"
 COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WEBVIEW2_ROOT}/lib/x64/WebView2Loader.dll" "$<TARGET_FILE_DIR:wyytracker>/WebView2Loader.dll")