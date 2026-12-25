#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ESP="${SCRIPT_DIR}/build/esp"
OVMF="/usr/share/ovmf/OVMF.fd"

if [ ! -f "${OVMF}" ]; then
    OVMF="/usr/share/qemu/OVMF.fd"
fi

KVM_ARGS=(-cpu max -smp 2)
if [ -r /dev/kvm ] && [ -w /dev/kvm ]; then
    KVM_ARGS=(-enable-kvm -cpu host -smp 4)
fi

exec qemu-system-x86_64 \
    "${KVM_ARGS[@]}" \
    -bios "${OVMF}" \
    -drive format=raw,readonly=on,if=virtio,file="fat:ro:${ESP}" \
    -m 512M \
    -vga std \
    -netdev user,id=net0 \
    -device virtio-net-pci,netdev=net0,romfile="" \
    -serial stdio \
    "$@"
