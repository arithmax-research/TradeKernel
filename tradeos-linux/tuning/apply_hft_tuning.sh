# TradeOS Linux — Ultra-Low-Latency Trading OS Profile & Provisioner
# Apply on a minimal Ubuntu/Debian/Arch host or inside the TradeOS ISO image.
# Usage: sudo ./apply_hft_tuning.sh [trading_cores_csv] [nic_iface]
# Example: sudo ./apply_hft_tuning.sh 2,3,4,5 eth0

set -euo pipefail

TRADING_CORES="${1:-2,3}"
NIC_IFACE="${2:-eth0}"

echo "============================================================"
echo "  TradeOS Linux — HFT Kernel & System Tuning"
echo "  Isolated Trading Cores : ${TRADING_CORES}"
echo "  Primary Market NIC     : ${NIC_IFACE}"
echo "============================================================"

# 1. Generate GRUB low-latency kernel parameters
GRUB_SNIPPET="/etc/default/grub.d/99-tradeos-hft.cfg"
cat <<EOF > /tmp/99-tradeos-hft.cfg
# TradeOS HFT Kernel Parameters
# - isolcpus / nohz_full / rcu_nocbs: keep OS scheduler & RCU off trading cores
# - intel_idle.max_cstate=0 / processor.max_cstate=1: eliminate C-state wakeup jitter
# - hugepagesz=2M hugepages=1024: pre-allocated 2GB hugepages for order books & rings
# - skew_tick=1 tsc=reliable clocksource=tsc: deterministic nanosecond clock
GRUB_CMDLINE_LINUX_DEFAULT="\$GRUB_CMDLINE_LINUX_DEFAULT isolcpus=managed_irq,domain,${TRADING_CORES} nohz_full=${TRADING_CORES} rcu_nocbs=${TRADING_CORES} intel_idle.max_cstate=0 processor.max_cstate=1 skew_tick=1 tsc=reliable clocksource=tsc hugepagesz=2M hugepages=1024 transparent_hugepage=never audit=0 nmi_watchdog=0"
EOF

if [ "$(id -u)" -eq 0 ]; then
    mkdir -p /etc/default/grub.d
    cp /tmp/99-tradeos-hft.cfg "${GRUB_SNIPPET}"
    echo "[OK] Installed ${GRUB_SNIPPET} (run update-grub && reboot to activate)"
else
    echo "[INFO] Non-root mode: generated /tmp/99-tradeos-hft.cfg"
fi

# 2. Ultra-low-latency sysctl network & VM profile
cat <<'EOF' > /tmp/99-tradeos-sysctl.conf
# TradeOS Ultra-Low-Latency Network & VM Tuning
net.core.busy_poll = 50
net.core.busy_read = 50
net.core.rmem_max = 134217728
net.core.wmem_max = 134217728
net.core.rmem_default = 16777216
net.core.wmem_default = 16777216
net.core.netdev_max_backlog = 250000
net.core.optmem_max = 67108864

net.ipv4.tcp_rmem = 4096 87380 134217728
net.ipv4.tcp_wmem = 4096 65536 134217728
net.ipv4.tcp_low_latency = 1
net.ipv4.tcp_timestamps = 0
net.ipv4.tcp_sack = 1
net.ipv4.tcp_nodelay = 1
net.ipv4.tcp_fastopen = 3
net.ipv4.tcp_tw_reuse = 1

# Prevent swapping & reduce dirty-page writeback stalls
vm.swappiness = 0
vm.dirty_background_ratio = 1
vm.dirty_ratio = 5
vm.stat_interval = 120

# Disable RT throttling so pinned FIFO strategies are never preempted by OS
kernel.sched_rt_runtime_us = -1
kernel.numa_balancing = 0
EOF

if [ "$(id -u)" -eq 0 ]; then
    cp /tmp/99-tradeos-sysctl.conf /etc/sysctl.d/99-tradeos.conf
    sysctl --system >/dev/null 2>&1 || true
    echo "[OK] Applied /etc/sysctl.d/99-tradeos.conf"

    # 3. Lock CPU frequency scaling to performance
    for gov in /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
        [ -f "$gov" ] && echo performance > "$gov" 2>/dev/null || true
    done

    # 4. Disable NIC interrupt coalescing for minimum packet latency
    if command -v ethtool >/dev/null 2>&1 && ip link show "${NIC_IFACE}" >/dev/null 2>&1; then
        ethtool -C "${NIC_IFACE}" rx-usecs 0 tx-usecs 0 2>/dev/null || true
        ethtool -K "${NIC_IFACE}" gro off lro off tso off gso off 2>/dev/null || true
        echo "[OK] Tuned NIC ${NIC_IFACE} (zero coalescing, offloads minimized)"
    fi
else
    echo "[INFO] Non-root mode: generated /tmp/99-tradeos-sysctl.conf"
fi

echo "Done."
