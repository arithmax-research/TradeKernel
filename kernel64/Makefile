CC = gcc
LD = ld
CFLAGS = -m64 -O2 -ffreestanding -fno-stack-protector -fno-pic -mno-red-zone -Wall -Wextra -c
ASFLAGS = -m64 -c
LDFLAGS = -m elf_x86_64 -nostdlib -T linker.ld
FT_FLAGS = $(shell pkg-config --cflags --libs freetype2)

BUILD_DIR = build
ESP_DIR = $(BUILD_DIR)/esp
KERNEL_ELF = $(BUILD_DIR)/tradekernel64.elf
EFI_BOOT = $(ESP_DIR)/EFI/BOOT/BOOTX64.EFI

all: $(EFI_BOOT)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/gen_fonts: gen_fonts.c | $(BUILD_DIR)
	$(CC) -O2 gen_fonts.c $(FT_FLAGS) -o $@

fonts_aa.h: $(BUILD_DIR)/gen_fonts
	$(BUILD_DIR)/gen_fonts fonts_aa.h

$(BUILD_DIR)/boot.o: boot.S | $(BUILD_DIR)
	$(CC) $(ASFLAGS) boot.S -o $@

$(BUILD_DIR)/kernel.o: kernel.c fonts_aa.h subsystems.h virtio_net.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) kernel.c -o $@

$(KERNEL_ELF): $(BUILD_DIR)/boot.o $(BUILD_DIR)/kernel.o linker.ld
	$(LD) $(LDFLAGS) $(BUILD_DIR)/boot.o $(BUILD_DIR)/kernel.o -o $@

$(EFI_BOOT): $(KERNEL_ELF) grub.cfg
	mkdir -p $(ESP_DIR)/EFI/BOOT $(ESP_DIR)/boot/grub
	cp $(KERNEL_ELF) $(ESP_DIR)/boot/tradekernel64.elf
	cp grub.cfg $(ESP_DIR)/boot/grub/grub.cfg
	grub-mkstandalone -O x86_64-efi -o $(EFI_BOOT) \
		"boot/grub/grub.cfg=grub.cfg" \
		"boot/tradekernel64.elf=$(KERNEL_ELF)"

run: $(EFI_BOOT)
	./run_qemu.sh

clean:
	rm -rf $(BUILD_DIR)

.PHONY: all run clean
