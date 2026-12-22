cmake_minimum_required(VERSION 3.24)

project(whale_pet_cpp
    VERSION 0.1.0
    DESCRIPTION "鲸鱼娘桌宠 C++ (Qt 6) 重构版"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Widgets)
qt_standard_project_setup()

# 可复用的核心库（窗口/配置/日志/后续的语音、DSH、OCR 等都挂这里，便于单测）
add_library(pet_cpp_core STATIC
    src/core/Paths.cpp
    src/core/Paths.h
    src/core/Config.cpp
    src/core/Config.h
    src/core/Logging.cpp
    src/core/Logging.h
    src/ui/PetWindow.cpp
    src/ui/PetWindow.h
    src/app/AppController.cpp
    src/app/AppController.h
)
target_include_directories(pet_cpp_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(pet_cpp_core PUBLIC Qt6::Core Qt6::Gui Qt6::Widgets)
target_compile_definitions(pet_cpp_core PUBLIC PET_CPP_VERSION="${PROJECT_VERSION}")
if(MSVC)
    target_compile_options(pet_cpp_core PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
endif()

qt_add_executable(whale_pet_cpp WIN32 src/main.cpp)
set_target_properties(whale_pet_cpp PROPERTIES
    OUTPUT_NAME "whale-pet-cpp"
    WIN32_EXECUTABLE TRUE
)
target_link_libraries(whale_pet_cpp PRIVATE pet_cpp_core)
if(MSVC)
    target_compile_options(whale_pet_cpp PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(pet_cpp_tests tests/test_core.cpp)
    set_target_properties(pet_cpp_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_tests PRIVATE pet_cpp_core Qt6::Test)
    target_compile_definitions(pet_cpp_tests PRIVATE PET_CPP_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
    if(MSVC)
        target_compile_options(pet_cpp_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_tests COMMAND pet_cpp_tests)
    set_tests_properties(pet_cpp_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
