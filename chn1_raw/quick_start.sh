#!/usr/bin/env bash
# Three-PC stand. No SSH required, no ulimit change, no silent UDP fallback.
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
usage() { cat <<'HELP'
Usage: bash quick_start.sh prepare | register 1|2|3 | isolation | 1|2|3 [seconds]
Options: IFACE, PEER_DIR, PIN_CPU, CPU_GOVERNOR, TX_USECS. See QUICK_START.md.
HELP
}
die() { echo "quick_start: $*" >&2; exit 1; }
warn() { echo "quick_start: warning: $*" >&2; }

wait_for_link() {
    local carrier=$1 attempt
    for ((attempt=0; attempt<12; ++attempt)); do
        [[ $(cat "$carrier" 2>/dev/null) == 1 ]] && return 0
        sleep 0.5
    done
    die "no Ethernet carrier on $iface; check the lab cable"
}

set_coalescing() {
    local field=$1 current
    current=$(awk -v field="$field:" '$1 == field { print $2 }' <<< "$coalescing")
    [[ $current == 0 ]] && return 0
    if ! "${launcher[@]}" ethtool -C "$iface" "$field" 0; then
        warn "$iface: could not apply $field=0"
    fi
}

setup_af_packet() {
    local netdev=/sys/class/net/$iface coalescing governor_file
    local -a rx_queues governor_files
    command -v ethtool >/dev/null || die 'ethtool is required'
    [[ -d $netdev ]] || die "unknown interface $iface"
    if ((EUID != 0)); then
        sudo -v
        launcher=(sudo --)
    fi
    "${launcher[@]}" ip link set dev "$iface" up
    wait_for_link "$netdev/carrier"

    shopt -s nullglob
    rx_queues=("$netdev"/queues/rx-*)
    if [[ ${#rx_queues[@]} != 1 || ${rx_queues[0]:-} != "$netdev/queues/rx-0" ]]; then
        "${launcher[@]}" ethtool -L "$iface" combined 1 || die "cannot set one combined queue on $iface"
        wait_for_link "$netdev/carrier"
        rx_queues=("$netdev"/queues/rx-*)
        [[ ${#rx_queues[@]} == 1 && ${rx_queues[0]} == "$netdev/queues/rx-0" ]] ||
            die "$iface still has a different RX queue layout; expected only rx-0"
    fi

    coalescing=$("${launcher[@]}" ethtool -c "$iface" 2>/dev/null) || coalescing=''
    set_coalescing rx-usecs
    if [[ ${TX_USECS:-} == 0 ]]; then set_coalescing tx-usecs; fi
    if coalescing=$("${launcher[@]}" ethtool -c "$iface" 2>/dev/null); then
        awk '$1 == "rx-usecs:" || $1 == "tx-usecs:" { print }' <<< "$coalescing"
        if [[ $(awk '$1 == "rx-usecs:" {print $2}' <<< "$coalescing") != 0 ]]; then
            warn "$iface: rx-usecs=0 was not confirmed"
        fi
        if [[ ${TX_USECS:-} == 0 && $(awk '$1 == "tx-usecs:" {print $2}' <<< "$coalescing") != 0 ]]; then
            warn "$iface: tx-usecs=0 was not confirmed"
        fi
    else
        warn "$iface: cannot read coalescing settings"
    fi
    wait_for_link "$netdev/carrier"

    if [[ -n ${CPU_GOVERNOR:-} ]]; then
        governor_files=(/sys/devices/system/cpu/cpufreq/policy*/scaling_governor)
        ((${#governor_files[@]})) || die 'no CPU frequency governor controls found'
        for governor_file in "${governor_files[@]}"; do
            if [[ $(<"$governor_file") != "$CPU_GOVERNOR" ]]; then
                printf '%s\n' "$CPU_GOVERNOR" | "${launcher[@]}" tee "$governor_file" >/dev/null ||
                    die "cannot set $CPU_GOVERNOR on $governor_file"
            fi
            [[ $(<"$governor_file") == "$CPU_GOVERNOR" ]] || die "governor did not change on $governor_file"
        done
        echo "CPU governor: $CPU_GOVERNOR"
    fi
}

cmd=${1:-help}
if [[ $cmd == help || $cmd == --help || $cmd == -h ]]; then usage; exit 0; fi
iface=${IFACE:-enp1s0f0}
peers=${PEER_DIR:-config}
if [[ $cmd == isolation ]]; then exec python3 scripts/isolation.py plan; fi
if [[ $cmd == register ]]; then
    [[ $# == 2 && $2 =~ ^[123]$ ]] || die 'register needs PC number 1, 2 or 3'
    read -r mac < "/sys/class/net/$iface/address" || die "cannot read MAC of $iface"
    [[ $mac =~ ^[0-9a-f][02468ace](:[0-9a-f]{2}){5}$ && $mac != 00:00:00:00:00:00 ]] || die 'expected unicast NIC MAC'
    mkdir -p -- "$peers"
    tmp=$(mktemp "$peers/.mac.XXXXXX")
    trap 'rm -f -- "$tmp"' EXIT
    printf '%s\n' "$mac" > "$tmp"
    chmod a+r "$tmp"
    mv -- "$tmp" "$peers/pc$2.mac"
    echo "PC$2 $iface $mac registered in $peers"
    exit 0
fi
if [[ $cmd == prepare ]]; then
    [[ $# == 1 ]] || die 'usage: bash quick_start.sh prepare'
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build -j"$(nproc)"
    ctest --test-dir build --output-on-failure
    echo "Build ready: AF_PACKET Ethernet"
    exit 0
fi
[[ $cmd =~ ^[123]$ ]] || { usage; exit 2; }
role=$cmd
duration=${2:-600}
(( $# <= 2 )) || die 'usage: bash quick_start.sh ROLE [seconds]'
[[ $duration =~ ^[1-9][0-9]{0,4}$ ]] && ((duration <= 86280)) || die 'duration must be 1..86280 s'
case ${CPU_GOVERNOR:-} in ''|performance|schedutil) ;; *) die 'CPU_GOVERNOR must be performance or schedutil';; esac
[[ -z ${TX_USECS:-} || $TX_USECS == 0 ]] || die 'TX_USECS must be 0'
if [[ -n ${PIN_CPU:-} ]]; then
    [[ $PIN_CPU =~ ^(0|[1-9][0-9]{0,2})$ ]] && ((PIN_CPU <= 255)) || die 'PIN_CPU must be 0..255'
fi
[[ -x build/chain_poc ]] || die 'run prepare first'
launcher=()
cpu=$(python3 scripts/isolation.py check)
for role_file in 1 2 3; do
    [[ -r $peers/pc$role_file.mac ]] || die "missing $peers/pc$role_file.mac; register all three PCs"
done
read -r registered_mac < "$peers/pc$role.mac"
if [[ -z ${IFACE:-} ]]; then
    matches=()
    for address_file in /sys/class/net/*/address; do
        if [[ $(<"$address_file") == "$registered_mac" ]]; then
            device_dir=${address_file%/address}
            matches+=("${device_dir##*/}")
        fi
    done
    (( ${#matches[@]} == 1 )) || die "cannot select one interface for $registered_mac; set IFACE explicitly"
    iface=${matches[0]}
fi
[[ -r /sys/class/net/$iface/address && $(<"/sys/class/net/$iface/address") == "$registered_mac" ]] ||
    die "$iface does not have the MAC registered for PC$role"
setup_af_packet
"${launcher[@]}" env PIN_CPU="$cpu" python3 scripts/isolation.py irq "$iface"
cfg=config/chain.conf.example
[[ -r config/chain.conf ]] && cfg=config/chain.conf
run_dir="$PWD/chain_out/quick_$(date +%Y%m%d_%H%M%S)_node${role}_$$"
mkdir -p "$run_dir"
# Responders get an extra 120 seconds to allow starting the other PCs manually.
# Only coordinator timing defines the measured experiment duration.
role_duration=$duration
if ((role != 1)); then role_duration=$((duration+120)); fi
args=(--config "$cfg" --peer-dir "$peers" --node-count 3 --chain-role "$role"
      --iface "$iface" --duration-s "$role_duration" --start-at-ms 0
      --start-delay-ms 0 --out-dir "$run_dir")
args+=(--cpu "$cpu")
echo "role=$role iface=$iface cpu=$cpu EtherType=0x88B5 duration=${role_duration}s"
echo "config=$cfg results=$run_dir"
# Run in the foreground and preserve the true exit status, even with tee.
set +e
"${launcher[@]}" "$PWD/build/chain_poc" "${args[@]}" 2>&1 | tee "$run_dir/node${role}.log"
rc=${PIPESTATUS[0]}
set -e
printf '%s\n' "$rc" > "$run_dir/node${role}.rc"
if ((role == 1)); then
    if [[ -s "$run_dir/chain_summary.txt" ]]; then
        ln -sfn "$run_dir" chain_out/latest_quick
        if [[ -x build/histogram_gen && -s "$run_dir/chain_samples.csv" ]]; then
            build/histogram_gen --csv "$run_dir/chain_samples.csv" --out-dir "$run_dir/plots" --bins 40 || echo 'Histogram not created; check CSV.' >&2
        fi
    fi
fi
echo "Exit code: $rc. Results: $run_dir"
exit "$rc"
