ENTRY(_start64)

SECTIONS {
    . = 0x00100000;

    .text ALIGN(4K) : {
        KEEP(*(.multiboot2))
        *(.text*)
    }

    .rodata ALIGN(4K) : {
        *(.rodata*)
    }

    .data ALIGN(4K) : {
        *(.data*)
    }

    .bss ALIGN(4K) : {
        *(COMMON)
        *(.bss*)
    }
}
