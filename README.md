# TradeKernel OS v2.5
**x86_64 Bare-Metal Real-Time Trading OS + Linux HFT Engine Suite**

![Build Status](https://img.shields.io/badge/build-passing-brightgreen.svg)
![Architecture](https://img.shields.io/badge/arch-x86__64%20UEFI-blue.svg)
![Compositor](https://img.shields.io/badge/GUI-1280x800x32%20TrueType%2060Hz-0ea5e9.svg)
![HFT Engine](https://img.shields.io/badge/SPSC%20Hot%20Path-Lock--Free-22c55e.svg)

## Overview
**TradeKernel** is a dual-track ultra-low-latency algorithmic trading operating system:
1. **`kernel64/` — Bare-Metal `x86_64` UEFI Trading Desktop OS**: Boots directly into 64-bit Long Mode (`PML4` paging + `SSE2`) with a **1280×800×32-bit RGBA 60 Hz double-buffered compositor**, **anti-aliased TrueType typography** (`Lato` & `DejaVu Sans Mono`), a **Graphical Applications Grid Launcher**, **8 built-in graphical trading & OS apps**, a built-in **Strategy Studio IDE + 100K-Tick Backtester**, **Pre-Trade Risk Guardian**, **FIX 4.4 Wire Inspector**, and **O(1) cache-aligned Slab & Lock-Free SPSC Ring primitives**.
2. **`tradeos-linux/` — Production Linux HFT Engine & Tuning Suite**: C++20 wait-free core-pinned trading engine (~10M+ ticks/sec), `isolcpus`/`nohz_full`/`busy_poll` HFT kernel & NIC tuning scripts, and a host Web Cockpit UI.

---

## Quick Start

### Prerequisites (Ubuntu / Debian)
```bash
sudo apt-get update
sudo apt-get install build-essential python3 python3-pil grub-efi-amd64-bin grub-common qemu-system-x86 ovmf
```

### Launch Bare-Metal x86_64 Trading Desktop OS (QEMU + KVM)
```bash
./run_tradeos.sh
```

### Other Modes
```bash
# Quick automated build + headless boot & C++20 benchmark verification
./quick_test.sh

# Run the C++20 2,000,000-tick Lock-Free SPSC + L2 Book benchmark on host Linux
./run_tradeos.sh --bench

# Launch the host Linux Web Cockpit on http://127.0.0.1:8090
./run_tradeos.sh --cockpit
```

---

## Desktop Environment & 8 Graphical Applications

Click **`[:: Applications]`** (top-left panel), **`[:: Apps]`** (bottom dock), any **left-edge desktop shortcut icon**, or press **`F1`** to open the **Applications Grid Launcher** and launch/focus any of the 8 graphical apps:

| # | Application | Capabilities |
| :- | :--- | :--- |
| `1` | **Terminal (`>_`)** | Full UNIX + Trading shell with command history (`Up` arrow), VFS commands, compiler/backtester CLI, process & memory tools |
| `2` | **L2 Order Book** | Live ticking BTC-USD depth ladder, volume bars, spread, one-click `BUY 1.0` / `SELL 1.0` / `FLATTEN` |
| `3` | **Strategy Studio (`{}`)** | Live code editor for `/strategies/*.c`, bytecode compiler, **100,000-tick historical backtester** with Equity Curve, & `Deploy Live` |
| `4` | **HFT Telemetry (`Hz`)** | Live `RDTSC` cycle-latency distribution chart, Net Inventory, Session PnL, `Algo: ACTIVE/PAUSED`, `Run 500K Bench` |
| `5` | **Risk Guardian (`!!`)** | Adjustable `+/-` Max Position collar, Max Order size & Drawdown checks, Passed/Rejected counters, **Emergency Kill-Switch** |
| `6` | **File Manager (`[]`)** | Point-and-click VFS explorer (`/strategies`, `/data`, `/etc`), live file preview, one-click `Open in Strategy Studio` |
| `7` | **System Monitor (`%`)** | Real `CPUID` processor info, `x86_64` PML4 & O(1) Slab memory bar, live `RT-FIFO` Process Table with `[Kill]` buttons |
| `8` | **Network & FIX (`<>`)** | Hardware CMOS RTC UTC clock, `netstat` active `FIX/ITCH/OUCH/WS` sockets with packet counters, live **FIX 4.4 wire stream** |

### Window Controls
- **Titlebar Drag**: Move any window freely across the desktop.
- **Traffic Lights (Top-Left of Each Window)**: **Red** = Close, **Yellow** = Minimize to Dock, **Green** = Maximize / Restore Fullscreen.
- **`Tile` Button (Top Panel)**: Restores the clean multi-window tiled workspace.

---

## Built-In Terminal Commands

```bash
# File System (VFS)
ls [dir]                # List files and directories (/strategies, /data, /etc)
cd <dir> | pwd          # Navigate directories
cat <file>              # Display file contents
mkdir <dir>             # Create directory
touch <file>            # Create empty file
write <file> <text>     # Write content to file
cp <src> <dst>          # Copy file
mv <src> <dst>          # Move / rename file
rm <file>               # Delete file
df                      # Show VFS inode & storage usage

# Strategy Studio, Compiler & Backtester
edit <file>             # Open strategy in graphical Strategy Studio IDE
compile <file>          # Compile strategy parameters & rules
backtest [file]         # Run 100,000-tick historical backtest & plot equity curve
run [file]              # Deploy compiled strategy as a live RT-FIFO process

# Process, Memory & Hardware Diagnostics
apps                    # Open the graphical Applications Grid Launcher
top | ps                # List running RT-FIFO & system processes
kill <pid>              # Terminate a deployed user strategy process
memstats | memcheck     # Inspect O(1) 64B Slab Arena & verify zero leaks
pgstats                 # Display x86_64 4-level PML4 virtual memory status
lspci | neofetch        # Enumerate PCIe devices & CPUID processor brand
date | uptime           # Read hardware CMOS RTC UTC clock & TSC uptime

# Networking & Live Trading
netstat | fix           # Inspect exchange sockets & live FIX 4.4 wire messages
buy <qty> | sell <qty>  # Execute pre-trade risk-checked market orders
book | pos | risk       # View top-of-book, net position/PnL, & risk status
bench                   # Run 500,000-tick Lock-Free SPSC Ring benchmark
```

---

## Repository Structure

```text
TradeKernel/
├── kernel64/                   # Bare-Metal x86_64 UEFI Trading Desktop OS
│   ├── boot.S                  # Multiboot2 UEFI 64-bit entry + 1280x800x32 GOP tag
│   ├── kernel.c                # 60Hz compositor, Window Manager, App Grid, 8 GUI apps & CLI
│   ├── subsystems.h            # VFS, CMOS RTC, RT process table, Risk Engine, FIX, Backtester
│   ├── gen_fonts.py            # TrueType (Lato + DejaVuSansMono) anti-aliased atlas generator
│   └── run_qemu.sh             # QEMU + OVMF + auto-KVM launcher
├── tradeos-linux/              # Host Linux Ultra-Low-Latency HFT Suite
│   ├── engine/                 # C++20 wait-free SPSC ring, L2 order book & RDTSCP profiler
│   ├── tuning/                 # isolcpus, nohz_full, busy_poll & NIC ethtool HFT scripts
│   └── desktop/                # Browser-based Trading OS Cockpit server (port 8090)
├── kernel/                     # Legacy 32-bit VGA text-mode educational kernel
├── run_tradeos.sh              # Unified build & run entrypoint
├── quick_test.sh               # Automated build, benchmark & QEMU boot smoke test
└── Makefile                    # Top-level build orchestration
```
