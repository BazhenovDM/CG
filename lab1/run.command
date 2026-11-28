#!/bin/sh
# Останавливаем запуск при ошибке команды или незаданной переменной.
set -eu
# Находим проект относительно скрипта и храним сборку вне проекта.
CG_PROJECT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
CG_CACHE_DIR="$HOME/Library/Caches/cg-lab1/build-lab1"
# Настраиваем Vulkan SDK и указываем macOS драйвер MoltenVK.
export VULKAN_SDK="${CG_VULKAN_SDK_ROOT:-$HOME/VulkanSDK/1.4.363.0}/macOS"
export VK_DRIVER_FILES="$VULKAN_SDK/share/vulkan/icd.d/MoltenVK_icd.json"
if [ ! -f "$VK_DRIVER_FILES" ]; then
    printf 'MoltenVK не найден: %s\n' "$VK_DRIVER_FILES" >&2
    exit 1
fi
export PATH="$VULKAN_SDK/bin:$PATH"
export DYLD_LIBRARY_PATH="$VULKAN_SDK/lib${DYLD_LIBRARY_PATH:+:$DYLD_LIBRARY_PATH}"
export VK_ADD_LAYER_PATH="$VULKAN_SDK/share/vulkan/explicit_layer.d${VK_ADD_LAYER_PATH:+:$VK_ADD_LAYER_PATH}"
# Папка кэша хранит сборку и журнал отдельно от исходников проекта.
mkdir -p "$CG_CACHE_DIR"
printf 'Сборка лабораторной…\n'
# CMake настраивает Ninja, Ninja собирает приложение; вывод ошибок пишется в журнал.
if ! cmake -S "$CG_PROJECT_DIR" -B "$CG_CACHE_DIR" -G Ninja \
    -DCMAKE_BUILD_TYPE=Debug -DCMAKE_OSX_ARCHITECTURES=arm64 > "$CG_CACHE_DIR/build.log" 2>&1 \
    || ! cmake --build "$CG_CACHE_DIR" --parallel >> "$CG_CACHE_DIR/build.log" 2>&1; then
    cat "$CG_CACHE_DIR/build.log" >&2
    exit 1
fi
# Запускаем собранное приложение вместо оболочки скрипта.
exec "$CG_CACHE_DIR/lab1"
