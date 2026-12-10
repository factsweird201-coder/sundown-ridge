#!/bin/zsh
# Builds the browser (WebAssembly + WebGPU) version into web/dist.
# Needs: emscripten (brew install emscripten). Shaders: python3 tools/web/build_shaders.py
set -e
cd "${0:A:h}/../.."
python3 tools/embed.py
mkdir -p build/webobj web/dist
FLAGS=(-std=c++17 -O2 -ffast-math -DNOMINMAX -Wno-unused-variable -Wno-unused-function -Wno-missing-braces -Wno-c++11-narrowing -Isrc)
SRCS=(src/Common.cpp src/web/PlatformWeb.cpp src/web/GfxWeb.cpp src/Mesh.cpp src/Renderer.cpp src/Foliage.cpp src/Skinned.cpp src/Environment.cpp
      src/World.cpp src/WorldMeshes.cpp src/WorldGen.cpp src/Interiors.cpp src/Ui.cpp src/Audio.cpp src/Characters.cpp src/Game.cpp src/GameWorld.cpp src/GameHud.cpp src/Story.cpp src/Law.cpp src/Talk.cpp src/Encounters.cpp src/Cutscene.cpp src/main.cpp)
objs=()
for f in "${SRCS[@]}"; do
  o=build/webobj/${${f:t}%.cpp}.o
  if [[ ! -f $o || $f -nt $o || src/ShaderSources.inc -nt $o || -n $(find src -name '*.h' -newer $o 2>/dev/null) ]]; then
    echo "  EMCC $f"
    nice -n 19 em++ $FLAGS -c $f -o $o
  fi
  objs+=($o)
done
[[ "$1" == "compile" ]] && exit 0
LINK=(-sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=268435456 -sMAXIMUM_MEMORY=4294967296 -sSTACK_SIZE=8388608
      '-sEXPORTED_RUNTIME_METHODS=["FS","UTF8ToString","addRunDependency","removeRunDependency"]' -sENVIRONMENT=web
      -sFORCE_FILESYSTEM=1 --js-library web/gfx_lib.js --pre-js web/gfx.js --pre-js web/platform.js)
nice -n 19 em++ $FLAGS $objs -o web/dist/sundown.js $LINK
cp web/gen/shaders.js web/dist/shaders.js
# cache busting: stamp a build id into every URL index.html loads
SRVER=$(cat web/dist/sundown.wasm web/dist/sundown.js web/dist/shaders.js | md5 -q | cut -c1-10)
sed "s/__SRVER__/$SRVER/g" web/index.html > web/dist/index.html
# assets: gzipped individually, unpacked in the browser by index.html (DecompressionStream)
[[ -d build/webdata ]] || python3 tools/web/shrink_data.py
mkdir -p web/dist/data
(cd build/webdata && find . -type f \( -name '*.tex' -o -name '*.chr' \) | sed 's|^\./||') | while read f; do
  out=web/dist/data/${f//\//_}.gz
  if [[ ! -f $out || build/webdata/$f -nt $out ]]; then echo "  GZ $f"; nice -n 19 gzip -6 -c build/webdata/$f > $out; fi
done
(cd build/webdata && find . -type f \( -name '*.tex' -o -name '*.chr' \) | sed 's|^\./||' | while read f; do printf '%s %s\n' "$f" $(stat -f %z ../../web/dist/data/${f//\//_}.gz); done) > web/dist/data/files.txt
echo "built web/dist"
