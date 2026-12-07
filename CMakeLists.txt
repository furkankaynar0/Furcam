cmake_minimum_required(VERSION 3.21)
project(FurCAM VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets)

if(MSVC)
  add_compile_options(/utf-8 /W3)
else()
  add_compile_options(-Wall -Wextra)
endif()

# Çekirdek: arayüzden bağımsız geometri ve veri kodu (testlerde de kullanılır)
add_library(furcamcore STATIC
  src/Mesh.cpp
  src/Stock.cpp
  src/Tool.cpp
  src/TestParts.cpp
  src/Mesh.h
  src/Stock.h
  src/Tool.h
  src/TestParts.h
)
target_include_directories(furcamcore PUBLIC src)
target_link_libraries(furcamcore PUBLIC Qt6::Core Qt6::Gui)

# Uygulama
add_executable(FurCAM WIN32
  src/main.cpp
  src/MainWindow.cpp
  src/Viewer.cpp
  src/ToolLibraryDialog.cpp
)
target_link_libraries(FurCAM PRIVATE furcamcore Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets)

# Testler
enable_testing()
add_executable(furcam_tests tests/test_core.cpp)
target_link_libraries(furcam_tests PRIVATE furcamcore)
add_test(NAME furcam_tests COMMAND furcam_tests)

target_compile_definitions(FurCAM PRIVATE FURCAM_VERSION="${PROJECT_VERSION}")

install(TARGETS FurCAM RUNTIME DESTINATION .)
