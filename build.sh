#!/bin/zsh
# Cross-compiles Sundown Ridge for Windows x64 (DirectX 12) with MinGW-w64.
set -e
cd "${0:A:h}"
python3 tools/embed.py
CXX=x86_64-w64-mingw32-g++
FLAGS=(-std=c++17 -O2 -DWIDL_EXPLICIT_AGGREGATE_RETURNS -DNOMINMAX -Wall -Wno-unused-variable -Wno-unused-function -Wno-missing-braces -ffast-math -march=x86-64-v2)
LIBS=(-static -ld3d12 -ldxgi -lole32 -luser32 -lgdi32 -lwinmm -lshell32 -luuid)
mkdir -p build/obj
ENGINE=(src/Common.cpp src/Platform.cpp src/Gfx.cpp src/Mesh.cpp src/Renderer.cpp src/Foliage.cpp src/Skinned.cpp src/Environment.cpp src/World.cpp src/WorldMeshes.cpp src/WorldGen.cpp src/Interiors.cpp)
GAME=(src/Ui.cpp src/Audio.cpp src/Characters.cpp src/Game.cpp src/GameWorld.cpp src/GameHud.cpp src/Story.cpp src/Law.cpp src/Talk.cpp src/Encounters.cpp src/Cutscene.cpp src/main.cpp)
objs=()
for f in "${ENGINE[@]}" "${GAME[@]}"; do
  [[ -f $f ]] || continue
  o=build/obj/${${f:t}%.cpp}.o
  if [[ ! -f $o || $f -nt $o || src/ShaderSources.inc -nt $o || -n $(find src -name '*.h' -newer $o 2>/dev/null) ]]; then
    echo "  CXX $f"
    nice -n 19 $CXX $FLAGS -c $f -o $o
  fi
  objs+=($o)
done
wait
if [[ "$1" == "scenetest" ]]; then
  eng=(); for f in "${ENGINE[@]}"; do eng+=(build/obj/${${f:t}%.cpp}.o); done
  $CXX $FLAGS test/scenetest.cpp $eng -o build/scenetest.exe $LIBS -mwindows
  echo "built build/scenetest.exe"
else
  $CXX $FLAGS $objs -o build/SundownRidge.exe $LIBS -mwindows
  echo "built build/SundownRidge.exe"
fi
