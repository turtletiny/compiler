#!/bin/bash
# Compiles and runs every example, and checks that every broken program gives the right error.
cd "$(dirname "$0")" || exit 1
export root=$PWD/.. out=$PWD/../build/tests
mkdir -p "$out"
rm -f "$out"/*.err

example() {
    name=$(basename "$1" .expected)
    { "$root/build/langc" "$root/examples/$name.lang" "$out/$name.cpp" &&
      g++ -std=c++23 -Wall -Wextra -I "$root/runtime" -o "$out/$name" "$out/$name.cpp" &&
      timeout 10 "$out/$name" 2> "$out/$name.err"
      code=$?
      cat "$out/$name.err" 2>/dev/null  # kept apart, so the order is always the same
      echo "exit $code"; } > "$out/$name.out" 2>&1
    if diff "$1" "$out/$name.out" > "$out/$name.diff"; then echo "ok   $name"; else echo "FAIL $name"; head -30 "$out/$name.diff"; fi
}
error() {
    want=$(sed -n '1s|^// expect: ||p' "$1")
    got=$(timeout 10 "$root/build/langc" "$1" 2>&1 >/dev/null)
    code=$?
    if [[ $code -eq 1 && $got == *"$want"* ]]; then echo "ok   $1"; else echo "FAIL $1 (exit $code): $got"; fi
}
export -f example error

results=$( { printf 'example %s\n' *.expected; printf 'error %s\n' errors/*.lang; } | xargs -P 4 -I{} bash -c '{}')
echo "$results" | grep -v '^ok'
echo "$(echo "$results" | grep -c '^ok') passed, $(echo "$results" | grep -c '^FAIL') failed"
! echo "$results" | grep -q '^FAIL'
