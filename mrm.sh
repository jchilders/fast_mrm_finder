# mrm [DIR] — print the most-recently-modified file under DIR (default: .)
#
# Skips VCS / dependency / build dirs, because in a real source tree the
# literally-newest file by mtime is usually junk you don't care about
# (node_modules after `npm install`, .git after a fetch, a build dir after
# compiling). Pure mtime; assumes time collisions are unlikely.
#
# Portable across GNU and BSD/macOS userlands: the walker emits NUL-separated
# paths (fd if installed — parallel and .gitignore-aware — else find -prune),
# and the stat flavor is detected at the batch-stat stage.
#
# Source this from your shell rc, or copy the body into a script.
mrm() {
  local root="${1:-.}"
  local fd
  fd=$(command -v fd || command -v fdfind) 2>/dev/null

  {
    if [ -n "$fd" ]; then
      "$fd" -t f -0 . "$root"
    else
      find "$root" \
        \( -name .git -o -name node_modules -o -name vendor \
           -o -name target -o -name dist -o -name build \) -prune -o \
        -type f -print0
    fi
  } \
  | if stat --version >/dev/null 2>&1; then
      xargs -0 stat --printf '%Y\t%n\n'     # GNU: epoch<TAB>name
    else
      xargs -0 stat -f '%m%t%N'             # BSD/macOS: same via %t tab
    fi \
  | awk -F'\t' '$1>m{m=$1; f=$2} END{if(f) print f}'
}
