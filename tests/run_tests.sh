#!/bin/sh
# Run the in-repo regression suite. Build first with `ninja check`.
set -eu

cd "$(dirname "$0")/.."

for test in tests/test_world tests/test_sites tests/test_settings tests/test_daynight tests/test_ai_simd tests/test_enemy_nav tests/test_ragdoll tests/test_physworld tests/test_projectiles; do
    echo "== $test =="
    "$test"
done

echo "All regression tests passed."
