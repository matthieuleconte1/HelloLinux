#!/usr/bin/env bash
# Vérifie qu'aucun fichier ELF de l'archive ne demande une glibc ou une libstdc++ plus récente que la base visée
# (Ubuntu 22.04 par défaut : glibc 2.35, libstdc++ de GCC 12).
#
#   packaging/check-abi.sh <dossier de l'archive décompressée>
#
# Variables : MAX_GLIBC, MAX_GLIBCXX, MAX_CXXABI.
set -euo pipefail
ROOT="${1:?usage : check-abi.sh <dossier>}"
MAX_GLIBC="${MAX_GLIBC:-2.35}"
MAX_GLIBCXX="${MAX_GLIBCXX:-3.4.30}"
MAX_CXXABI="${MAX_CXXABI:-1.3.13}"

newest() { sort -V | tail -n1; }
newer() { [[ "$1" != "$2" && "$(printf '%s\n%s\n' "$1" "$2" | newest)" == "$1" ]]; }

status=0
while read -r file; do
    file -b "$file" | grep -q '^ELF' || continue
    symbols=$(objdump -T "$file" 2>/dev/null | grep -oE '\b(GLIBC|GLIBCXX|CXXABI)_[0-9.]+' | sort -u || true)
    for kind in GLIBC GLIBCXX CXXABI; do
        max_var="MAX_$kind"
        found=$(grep -oE "^${kind}_[0-9.]+\$" <<<"$symbols" | sed "s/^${kind}_//" | newest || true)
        [[ -n "$found" ]] || continue
        if newer "$found" "${!max_var}"; then
            echo "✗ ${file#"$ROOT"/} : ${kind}_$found > ${kind}_${!max_var}"
            status=1
        fi
    done
done < <(find "$ROOT" -type f \( -name '*.so' -o -name '*.so.*' -o -path '*/bin/hello' \))

if (( status == 0 )); then
    echo "✓ ABI : glibc ≤ $MAX_GLIBC, libstdc++ ≤ $MAX_GLIBCXX, CXXABI ≤ $MAX_CXXABI"
fi
exit "$status"
