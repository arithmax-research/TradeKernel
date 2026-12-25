# TradeKernel OS v3.0 — Pure C/C++20 Root Build System (Zero Python)
all: kernel64 linux-os

kernel64:
	$(MAKE) -C kernel64

linux-os:
	$(MAKE) -C tradeos-linux

run: kernel64
	./kernel64/run_qemu.sh

desktop: linux-os
	./tradeos-linux/desktop/tradeos-desktop

bench: linux-os
	./tradeos-linux/engine/tradeos-engine --ticks 2000000

clean:
	$(MAKE) -C kernel64 clean
	$(MAKE) -C tradeos-linux clean

.PHONY: all kernel64 linux-os run desktop bench clean
