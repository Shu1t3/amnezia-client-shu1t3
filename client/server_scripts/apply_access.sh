set -u
umask 077
work=$1
container=$2
protocol=$3
pending="/run/lock/amnezia-access-$container.pending"
committing=0

finish() {
    trap - EXIT
    if [ "$committing" = 1 ] && [ "$1" != uncertain ]; then
        rm -f "$pending" || set -- uncertain
    fi
    rm -f "$work/apply"
    rm -rf "$work/files"
    printf '%s\n' "$1" > "$work/result.tmp"
    mv "$work/result.tmp" "$work/result"
    exit
}
trap 'finish uncertain' EXIT

remote() {
    docker exec -i "$container" "$@"
}

fingerprint() {
    remote sh -c 'if [ -f "$1" ]; then sha256sum "$1"; elif [ ! -e "$1" ]; then echo missing; else exit 1; fi' sh "$1" | {
        read -r hash rest && printf '%s\n' "$hash"
    }
}

restart_xray() {
    docker restart "$container" >/dev/null || return 1
    for attempt in 1 2 3 4 5 6; do
        if remote pgrep -x xray >/dev/null 2>&1; then
            sleep 1
            remote pgrep -x xray >/dev/null 2>&1 && return 0
        fi
        sleep 1
    done
    return 1
}

awg_runtime_fingerprint() {
    remote bash -c 'set -e; data=$(awg show awg0 allowed-ips); printf "%s\n" "$data" | LC_ALL=C sort | sha256sum' | {
        read -r hash rest && printf '%s\n' "$hash"
    }
}

sync_awg() {
    remote bash -s -- "$1" <<'SYNC_AWG'
set -eo pipefail
strip=$(mktemp)
trap 'rm -f "$strip"' EXIT
awg-quick strip "$1" > "$strip"
awg syncconf awg0 "$strip"
expected=$(awk -F= '/^[[:space:]]*PublicKey[[:space:]]*=/ { key=substr($0, index($0, "=")+1); sub(/#.*/, "", key); gsub(/[[:space:]]/, "", key); print key }' "$strip" | sort)
runtime=$(awg show awg0 peers | sort)
[ "$expected" = "$runtime" ]
SYNC_AWG
}

stage() {
    local destination=$1 source=$2
    docker cp "$source" "$container:$destination" && remote chmod 600 "$destination"
}

candidate_path() {
    local live=$1
    case "$live" in
        *.json) printf '%s.access-%s.json\n' "${live%.json}" "${work##*/}" ;;
        *) printf '%s.access-%s\n' "$live" "${work##*/}" ;;
    esac
}

replace() {
    local index=$1 from=$2 to=$3
    local live=${paths[index]}
    [ "$(fingerprint "$live")" = "$from" ] || return 1
    if [ "$to" = missing ]; then
        remote rm -f "$live"
    else
        remote mv -f "$(candidate_path "$live")" "$live"
    fi
    [ "$(fingerprint "$live")" = "$to" ]
}

cleanup_candidates() {
    for i in "${changed[@]}"; do
        remote rm -f "$(candidate_path "${paths[i]}")" >/dev/null 2>&1
    done
}

rollback() {
    local outcome=rolled_back i
    for i in "${written[@]}"; do
        if [ "${old[i]}" != missing ] && ! stage "$(candidate_path "${paths[i]}")" "$work/files/$i.old"; then
            outcome=uncertain
            continue
        fi
        replace "$i" "${new[i]}" "${old[i]}" || outcome=uncertain
    done
    if [[ " ${written[*]} " == *' 0 '* ]]; then
        if [ "$protocol" = awg ]; then
            sync_awg "${paths[0]}" || outcome=uncertain
        else
            restart_xray || outcome=uncertain
        fi
    fi
    cleanup_candidates
    finish "$outcome"
}

apply_access() {
    exec 9>"/run/lock/amnezia-access-$container.lock" || finish failed
    flock -w 15 -x 9 || finish changed
    [ ! -e "$pending" ] || finish uncertain
    local i candidate current
    local -a changed=() written=()
    for i in "${!paths[@]}"; do
        current=$(fingerprint "${paths[i]}")
        [ -n "$current" ] || finish failed
        [ "$current" = "${old[i]}" ] || finish changed
        if [ "${old[i]}" != "${new[i]}" ]; then
            changed+=("$i")
        fi
    done
    for i in "${changed[@]}"; do
        candidate=$(candidate_path "${paths[i]}")
        if [ "${new[i]}" != missing ] && { ! stage "$candidate" "$work/files/$i.new" ||
            [ "$(fingerprint "$candidate")" != "${new[i]}" ]; }; then
            cleanup_candidates
            finish failed
        fi
        if [ "${old[i]}" != missing ] &&
            [ "$(sha256sum "$work/files/$i.old" | cut -d' ' -f1)" != "${old[i]}" ]; then
            cleanup_candidates
            finish failed
        fi
    done
    if [[ " ${changed[*]} " == *' 0 '* ]] && [ "$protocol" = awg ] &&
        [ "$(awg_runtime_fingerprint)" != "$expected_awg_runtime" ]; then
        cleanup_candidates
        finish changed
    fi
    if [[ " ${changed[*]} " == *' 0 '* ]] && [ "$protocol" = xray ]; then
        candidate=$(candidate_path "${paths[0]}")
        if ! remote xray -test -format json -config "$candidate" >/dev/null 2>&1; then
            cleanup_candidates
            finish invalid
        fi
    fi
    : > "$pending" || finish failed
    committing=1
    for i in "${changed[@]}"; do
        if replace "$i" "${old[i]}" "${new[i]}"; then
            written=("$i" "${written[@]}")
        else
            if [ "$(fingerprint "${paths[i]}")" = "${new[i]}" ]; then
                written=("$i" "${written[@]}")
            fi
            rollback
        fi
    done
    if [[ " ${written[*]} " == *' 0 '* ]]; then
        if [ "$protocol" = awg ]; then
            sync_awg "${paths[0]}" || rollback
        else
            restart_xray || rollback
        fi
    fi
    for i in "${!paths[@]}"; do
        [ "$(fingerprint "${paths[i]}")" = "${new[i]}" ] || rollback
    done
    finish ok
}
