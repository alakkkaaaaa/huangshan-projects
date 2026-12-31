ENTRY(button_event)

SECTIONS
{
    . = 0x12438000;
    .text : {
        KEEP(*(.text.shortcut))
        . = 0x10;
        KEEP(*(.text.aod_panel))
        . = 0x40;
        KEEP(*(.text.rtc_init))
        *(.text .text.* .rodata .rodata.*)
    }
    /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .comment .note*) }
    ASSERT(SIZEOF(.text) <= 4096, "Shortcut must fit inside one flash sector")
}
