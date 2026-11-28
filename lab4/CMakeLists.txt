cmake_minimum_required(VERSION 3.20)
project(lab4 LANGUAGES C CXX)
# Для проекта нужен компилятор с поддержкой C++20.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
include(FetchContent)
# Vulkan SDK предоставляет заголовки, loader и компилятор шейдеров.
find_package(Vulkan REQUIRED)

# Те же библиотеки, что в шаблоне преподавателя, плюс GLM для матриц.
# Версии библиотек закреплены, чтобы сборка использовала ожидаемый набор.
FetchContent_Declare(glfw GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.5.1 GIT_SHALLOW TRUE)
FetchContent_Declare(vk-bootstrap GIT_REPOSITORY https://github.com/charles-lunarg/vk-bootstrap.git
    GIT_TAG v1.4.321 GIT_SHALLOW TRUE)
FetchContent_Declare(VulkanMemoryAllocator GIT_REPOSITORY https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git
    GIT_TAG v3.4.0 GIT_SHALLOW TRUE)
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.9 GIT_SHALLOW TRUE)
FetchContent_Declare(glm
    URL https://github.com/g-truc/glm/releases/download/1.0.3/glm-1.0.3.zip
    URL_HASH SHA256=1c0a0fced9b0d87c7b7bc94e40be490cff6d4c83c25db8488d8f33754e7fdeb2)
set(GLFW_BUILD_EXAMPLES OFF)
set(GLFW_BUILD_TESTS OFF)
set(GLFW_BUILD_DOCS OFF)
set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
# stb_image декодирует PNG из файла в массив пикселей перед загрузкой в Vulkan.
FetchContent_Declare(stb GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 003501f6d7a8668ce8b6d875e34dd97ad0d5d5b5)
FetchContent_MakeAvailable(glfw vk-bootstrap VulkanMemoryAllocator imgui glm stb)

# Собираем код лабораторной и исходники ImGui вместе в одно приложение.
add_executable(${PROJECT_NAME} source/main.cpp source/graphics_internal.cpp source/application.cpp
    source/graphics.cpp source/resources.cpp source/scene.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp
    ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp)
target_include_directories(${PROJECT_NAME} PRIVATE source ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${stb_SOURCE_DIR})
target_link_libraries(${PROJECT_NAME} PRIVATE glfw Vulkan::Vulkan vk-bootstrap::vk-bootstrap
    GPUOpen::VulkanMemoryAllocator glm::glm)
target_compile_definitions(${PROJECT_NAME} PRIVATE GLM_FORCE_DEPTH_ZERO_TO_ONE VK_ENABLE_BETA_EXTENSIONS
    LAB4_SHADER_DIR="${CMAKE_CURRENT_BINARY_DIR}/shaders/"
    # Приложение получает абсолютный путь к единственной текстуре независимо от рабочей папки.
    LAB4_TEXTURE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/texture.png")
if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /W4 /wd4201)
else()
    target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
endif()

# Компилируем GLSL в SPIR-V в папке сборки, не рядом с исходниками.
find_program(GLSLC glslc REQUIRED)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/shaders)
foreach(SHADER octahedron.vert octahedron.frag shadowmapping.vert)
    set(SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${SHADER})
    set(BINARY ${CMAKE_CURRENT_BINARY_DIR}/shaders/${SHADER}.spv)
    add_custom_command(OUTPUT ${BINARY}
        COMMAND ${GLSLC} --target-env=vulkan1.3 ${SOURCE} -o ${BINARY}
        DEPENDS ${SOURCE})
    list(APPEND SHADER_BINARIES ${BINARY})
endforeach()
add_custom_target(shaders DEPENDS ${SHADER_BINARIES})
add_dependencies(${PROJECT_NAME} shaders)
