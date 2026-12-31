/* The last 64 bytes of RAM are the black box, see system.c. Nothing else may use them. */
/* OE915 application area. The word at 0x400000 belongs to the loader's exception code. */
ENTRY(vectors)
MEMORY {
    code (rx)  : ORIGIN = 0x2020, LENGTH = 0x1dfe0
    ram  (rwx) : ORIGIN = 0x400020, LENGTH = 0x7fa0
}
SECTIONS {
    .text : {
        KEEP(*(.entry))
        . = ALIGN(4);
        *(.text*) *(.rodata*)
    } >code
    .data : { _data = .; *(.data.device) . = ALIGN(4); _qdata = .; *(.data*) _data_end = .; } >ram AT>code
    _load = LOADADDR(.data);
    _qload = _load + (_qdata - _data);
    .bss (NOLOAD) : ALIGN(4) {
        _zero = .;
        *(.bss.device)
        . = ALIGN(4);
        _qzero = .;
        *(.bss*) *(COMMON)
        . = ALIGN(4);
        _end = .;
    } >ram
    _top = ORIGIN(ram) + LENGTH(ram);
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*) }
}
ASSERT(_end + 4096 <= _top, "reserve the stack")
