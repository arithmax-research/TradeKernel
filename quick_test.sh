#!/usr/bin/env bash
# TradeKernel OS v2.5 — Automated Build, Benchmark & Headless Boot Verification
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "$0")" && pwd)"
cd "${ROOT_DIR}"

echo "[1/3] Building kernel64 & C++20 HFT Engine..."
make all

echo "[2/3] Running C++20 Lock-Free Engine Quick Benchmark (500K ticks)..."
./tradeos-linux/engine/tradeos-engine --ticks 500000

echo "[3/3] Verifying Bare-Metal x86_64 UEFI Kernel Boot in QEMU..."
SERIAL_OUT="/tmp/tradekernel_quicktest.log"
rm -f "${SERIAL_OUT}"
qemu-system-x86_64 \
    -cpu max -smp 2 \
    -bios /usr/share/ovmf/OVMF.fd \
    -drive format=raw,readonly=on,if=virtio,file=fat:ro:kernel64/build/esp \
    -netdev user,id=net0 -device virtio-net-pci,netdev=net0,romfile="" \
    -m 512M -vga std -display none \
    -serial "file:${SERIAL_OUT}" -no-reboot >/dev/null 2>&1 &
QPID=$!
sleep 4
kill -9 "${QPID}" 2>/dev/null || true
wait "${QPID}" 2>/dev/null || true

cat "${SERIAL_OUT}"
grep -q "\[READY\]" "${SERIAL_OUT}"
echo "[PASS] All TradeKernel v2.5 checks passed!"
