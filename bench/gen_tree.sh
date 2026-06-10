#!/usr/bin/env bash
set -euo pipefail
root="$1"; rm -rf "$root"; mkdir -p "$root"
mk() {
  local d="$1" n="$2" e="$3" i
  for ((i=0;i<20;i++)); do mkdir -p "$d/sub$i"; done
  for ((i=0;i<n;i++)); do : > "$d/sub$((i%20))/f$i.$e"; done
}
mk "$root/src" 500 rb
mk "$root/lib" 300 rb
mk "$root/node_modules" 15000 js
mk "$root/.git/objects" 4000 pack
sleep 1
newest="$root/src/sub3/NEWEST.rb"; : > "$newest"; touch -t 203001010000 "$newest"
echo "$newest"
