#!/bin/sh
# Copy the catalogs and write one tab-separated code and name per line.
# The previous index identifies our own files when a translation is removed.
set -eu
export LC_ALL=C

dest=$1
if [ -z "$dest" ] || [ "$dest" -ef src/languages ]; then
    printf 'Specify a separate output directory for language files.\n' >&2
    exit 1
fi
index="$dest/index.txt"
tab=$(printf '\t')

valid_code() {
    case "$1" in
        [a-z][a-z]|[a-z][a-z][a-z]|\
        [a-z][a-z][-_][A-Z][A-Z]|[a-z][a-z][a-z][-_][A-Z][A-Z])
            return 0 ;;
        *)  return 1 ;;
    esac
}

remove_old() {
    if [ -f "$index" ]; then
        while IFS="$tab" read -r code _; do
            if valid_code "$code" &&
                { [ "$1" = clean ] || [ ! -f "src/languages/$code.lang" ]; }
            then
                rm -f "$dest/$code.lang"
            fi
        done < "$index"
    fi
}

if [ "${2-}" = clean ]; then
    remove_old clean
    rm -f "$index" "$dest/en_US.lang"
    exit 0
fi

if [ ! -f src/languages/en_US.lang ]; then
    printf 'Missing src/languages/en_US.lang\n' >&2
    exit 1
fi

mkdir -p "$dest"
temp=$(mktemp "$dest/.index.XXXXXXXX")
trap 'rm -f "$temp"' EXIT
count=0
for path in src/languages/*.lang; do
    code=${path##*/}
    code=${code%.lang}
    count=$((count + 1))
    if [ "$count" -gt 256 ]; then
        printf 'At most 256 languages may be bundled.\n' >&2
        exit 1
    fi
    if ! valid_code "$code"; then
        printf 'Expected a name like en_US.lang or pt-BR.lang for %s\n' "$path" >&2
        exit 1
    fi
    if [ "$code" = en ] || [ "$code" = en-US ]; then
        printf 'The code %s is reserved for en_US.\n' "$code" >&2
        exit 1
    fi
    bytes=$(wc -c < "$path")
    if [ "$bytes" -gt 131072 ]; then
        printf 'Language file exceeds 128 KiB in %s\n' "$path" >&2
        exit 1
    fi
    # Match the C reader's UTF-8 BOM, CRLF and whitespace around keys.
    awk -v code="$code" '
        NR == 1 { sub(/^\357\273\277/, "") }
        { sub(/\r$/, "") }
        /^ *language\.code *=/ { sub(/^[^=]*=/, ""); id = $0; ids++ }
        /^ *language\.name *=/ { sub(/^[^=]*=/, ""); name = $0; names++ }
        END {
            if (ids != 1 || id != code || names != 1 || name !~ /[^ ]/ ||
                length(name) > 95 || name ~ /[[:cntrl:]]/)
                exit 1
            printf "%s\t%s\n", code, name
        }
    ' "$path" >> "$temp" || {
        printf 'Expected language.code=%s and a 1-95 byte name in %s\n' \
            "$code" "$path" >&2
        exit 1
    }
done

changed=0
for path in src/languages/*.lang; do
    target="$dest/${path##*/}"
    if ! cmp -s "$path" "$target"; then
        cp "$path" "$target"
        changed=1
    fi
done
remove_old sync
if [ "$changed" = 1 ] || ! cmp -s "$temp" "$index"; then
    chmod 644 "$temp"
    mv -f "$temp" "$index"
fi
