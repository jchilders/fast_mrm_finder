#!/usr/bin/env bash
set -euo pipefail
root="$1"; rm -rf "$root"; mkdir -p "$root"
mk(){ local d="$1" n="$2" e="$3" i; for ((i=0;i<40;i++)); do mkdir -p "$d/sub$i"; done
      for ((i=0;i<n;i++)); do : > "$d/sub$((i%40))/f$i.$e"; done; }
# Interleave source and junk creation so source inodes scatter on disk
mk "$root/node_modules/a" 5000 js
mk "$root/src" 6000 rb
mk "$root/node_modules/b" 5000 js
mk "$root/lib" 2000 rb
mk "$root/.git/objects" 4000 pack
mk "$root/node_modules/c" 5000 js
sleep 1
newest="$root/src/sub7/NEWEST.rb"; : > "$newest"; touch -t 203001010000 "$newest"
echo "$newest"
