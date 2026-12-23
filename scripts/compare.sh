#!/usr/bin/env bash
# Benchmarks two or more git revisions against each other.
#
# Usage: scripts/compare.sh [revision...]      (default: v1-baseline HEAD)
#        ROUNDS=20 scripts/compare.sh ...      (default: 9 rounds)
#
# Clock speed drifts while a benchmark runs, so running all of one build and then all of the other
# would mix up the drift with the difference between them. This alternates the builds and reports
# the median over all rounds.
set -euo pipefail

cd "$(dirname "$0")/.."
rounds=${ROUNDS:-9}
if [ $# -eq 0 ]; then
    set -- v1-baseline HEAD
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

for revision in "$@"; do
    commit=$(git rev-parse --short "$revision^{commit}")
    mkdir -p "$work/$commit/source"
    git archive "$commit" | tar -x -C "$work/$commit/source"
    cmake -S "$work/$commit/source" -B "$work/$commit/build" \
        -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF >/dev/null
    cmake --build "$work/$commit/build" --target orderbook_bench --parallel 4 >/dev/null
done

for ((round = 0; round < rounds; ++round)); do
    for revision in "$@"; do
        commit=$(git rev-parse --short "$revision^{commit}")
        "$work/$commit/build/orderbook_bench" 1 >"$work/$commit/$round.txt"
    done
done

# Prints the median of one column (counted from 1) of the lines that match a pattern.
median() {
    cat "$work/$1"/*.txt | tr -d ',' | awk -v pattern="$2" -v column="$3" '$0 ~ pattern { print $column }' |
        sort -n | awk '{ value[NR] = $1 } END { print value[int((NR + 1) / 2)] }'
}

first=$(git rev-parse --short "$1^{commit}")
sed '/^$/,$d' "$work/$first/0.txt"
echo
echo "Medians of $rounds interleaved rounds. Latency in ns, including clock overhead."
printf '%-24s %8s %9s %9s %11s %11s %11s %11s\n' \
    revision "M ops/s" "all p50" "all p99" "limit p50" "limit p99" "cancel p50" "cancel p99"
for revision in "$@"; do
    commit=$(git rev-parse --short "$revision^{commit}")
    printf '%-24s %8s %9s %9s %11s %11s %11s %11s\n' "$revision" \
        "$(median "$commit" '^  median' 2)" \
        "$(median "$commit" '^  all' 2)" "$(median "$commit" '^  all' 3)" \
        "$(median "$commit" '^  limit' 2)" "$(median "$commit" '^  limit' 3)" \
        "$(median "$commit" '^  cancel' 2)" "$(median "$commit" '^  cancel' 3)"
done
