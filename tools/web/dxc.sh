#!/bin/zsh
# Runs Microsoft's DXC (Windows build) under the gamebridge Wine. Paths are Mac paths; they are
# rewritten to Wine's Z: drive. Override GB_ROOT / DXC_EXE if your setup differs.
GB_ROOT=${GB_ROOT:-$HOME/gamebridge}
DXC_EXE=${DXC_EXE:-$HOME/.local/share/dxc/bin/x64/dxc.exe}
FW="$GB_ROOT/runtime/Frameworks"; EXT="$FW/renderer/d3dmetal/external"
export PATH="$GB_ROOT/engine10/wswine.bundle/bin:$PATH" WINEPREFIX="$GB_ROOT/bottle" WINEDEBUG=-all
export DYLD_FALLBACK_LIBRARY_PATH="$FW:$EXT:/usr/lib" DYLD_FALLBACK_FRAMEWORK_PATH="$FW:$EXT"
args=()
for a in "$@"; do [[ $a == /* ]] && args+=("Z:$a") || args+=("$a"); done
exec wine "$DXC_EXE" "${args[@]}"
