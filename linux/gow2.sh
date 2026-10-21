#!/usr/bin/env bash
# Starts the port. The game folder (default.xex and GearGame, from your own copy) is the first
# argument, or GOW2_GAME, or the folder remembered in ~/.config/gow2/game_root from the last run.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
conf=${XDG_CONFIG_HOME:-$HOME/.config}/gow2/game_root

game=${1:-${GOW2_GAME:-}}
[ -z "$game" ] && [ -f "$conf" ] && game=$(cat "$conf")
if [ -z "$game" ] || [ ! -f "$game/default.xex" ]; then
  echo "Usage: ./gow2.sh /path/to/game   (the folder that holds default.xex and GearGame)" >&2
  exit 1
fi
mkdir -p "$(dirname "$conf")"
printf '%s\n' "$game" > "$conf"
[ $# -gt 0 ] && shift

cd "$here"
exec ./gow2 --game_data_root="$game" "$@"
