#!/bin/sh
# Показывает меню поверх игры на Mac: ./menu_preview.sh [картинка] [Title ID]
# Стрелки выбирают пункт, Enter и Esc закрывают окно.
set -eu
cd "$(dirname "$0")"
IMAGE="${1:-../renders/scene_still.png}"
GAME="${2:-GTASA0000}"
./build_mac.sh
D=build/menu
mkdir -p "$D"
sips -z 544 960 -s format bmp "$IMAGE" --out "$D/game.bmp" >/dev/null
cp testdata/mac-settings.txt "$D/settings.txt"
: > "$D/history.txt"
: > "$D/categories.txt"
shift $(( $# > 2 ? 2 : $# ))
exec ./build/vita_launcher --library testdata/mac-library --history "$D/history.txt" \
    --categories "$D/categories.txt" --settings "$D/settings.txt" \
    --menu-preview "$D/game.bmp" "$GAME" 0 --menu-download "$@"
