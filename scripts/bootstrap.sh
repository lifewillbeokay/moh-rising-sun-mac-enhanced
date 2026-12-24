#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
deps="$PWD/.build/deps"
mkdir -p "$deps"
pin() {
    local path=$1 repo=$2 sha=$3
    if [ ! -d "$path/.git" ]; then
        git init -q "$path"
        git -C "$path" remote add origin "https://github.com/chrissotraidis/$repo.git"
    fi
    if ! git -C "$path" rev-parse --verify -q HEAD >/dev/null; then
        git -C "$path" fetch --no-tags --depth 1 origin "$sha"
        git -C "$path" checkout -q --detach FETCH_HEAD
    fi
    [ "$(git -C "$path" rev-parse HEAD)" = "$sha" ] || { echo "Unexpected revision in $path" >&2; exit 1; }
}
mg="$deps/ModernGekko"
pin "$mg" ModernGekko e98ae7ee1e76b3a0447eccdc86c313f9866bb3b1
core="$mg/vendor/dolphin"
pin "$core" RecompCore "$(git -C "$mg" rev-parse HEAD:vendor/dolphin)"
cd "$core"
# The upstream version generator compares HEAD to a local master ref.
git show-ref --verify --quiet refs/heads/master || git branch master HEAD
git submodule update --init --depth 1 --jobs 6 -- DolRecomp \
    Externals/{SDL/SDL,SFML/SFML,Vulkan-Headers,VulkanMemoryAllocator,cpp-ipc/cpp-ipc,cpp-optparse/cpp-optparse,cubeb/cubeb,curl/curl,enet/enet,fmt/fmt,glslang/glslang,hidapi/hidapi-src,imgui/imgui,implot/implot,libspng/libspng,libusb/libusb,lz4/lz4,minizip-ng/minizip-ng,pugixml/pugixml,spirv_cross/SPIRV-Cross,tinygltf/tinygltf,watcher/watcher,xxhash/xxHash,zlib-ng/zlib-ng,zstd/zstd}
