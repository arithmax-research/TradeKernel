#!/usr/bin/env bash
# TradeKernel OS v3.0 — Pure C/C++20 Unified Build & Launch Script (Zero Python)
# Usage:
#   ./run_tradeos.sh            -> Build & boot x86_64 Bare-Metal TradeKernel (1920x1080 + VirtIO-Net)
#   ./run_tradeos.sh --desktop  -> Build & launch Pure C++20 Native HiDPI Live-Data Trading Desktop
#   ./run_tradeos.sh --bench    -> Build & run C++20 2M-tick lock-free HFT benchmark

set -euo pipefail
ROOT_DIR="$(cd "$(dirname "$0")" && pwd)"
cd "${ROOT_DIR}"

MODE="${1:-os}"

echo "============================================================"
echo "  TradeKernel OS v3.0 — Pure C/C++20 Trading OS (Zero Python)"
echo "============================================================"

if [ "${MODE}" = "--bench" ]; then
    make -C tradeos-linux
    exec ./tradeos-linux/engine/tradeos-engine --ticks 2000000
fi

if [ "${MODE}" = "--desktop" ] || [ "${MODE}" = "--cockpit" ]; then
    make -C tradeos-linux
    shift || true
    exec ./tradeos-linux/desktop/tradeos-desktop "$@"
fi

for tool in gcc g++ ld pkg-config grub-mkstandalone qemu-system-x86_64; do
    if ! command -v "${tool}" >/dev/null 2>&1; then
        echo "Error: required tool '${tool}' not found."
        exit 1
    fi
done

echo "[1/2] Building Pure C++20 Live-Data Engine & Native Desktop..."
make -C tradeos-linux

echo "[2/2] Building x86_64 UEFI Bare-Metal TradeKernel (1920x1080 + VirtIO-Net)..."
make -C kernel64

echo ""
echo "Launching TradeKernel OS v3.0 in QEMU..."
echo "  - Seamless absolute mouse (no grab needed!) + [:: Applications] Grid (F1)"
echo "  - Real VirtIO-Net PCIe DMA driver: try 'ifconfig' or 'ping' in Terminal!"
echo "  - For live Binance/Coinbase internet feeds on native Linux: ./run_tradeos.sh --desktop"
echo ""

shift || true
exec ./kernel64/run_qemu.sh "$@"
