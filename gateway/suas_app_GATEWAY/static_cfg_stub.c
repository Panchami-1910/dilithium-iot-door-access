/* App-level workaround for missing static-cfg linker symbols.
 * The Wi-Fi stack expects these symbols from the linker script.
 * If the build doesn't use a -T script, we define them here.
 * Start == End => "no static cfg entries".
 */
__asm__(
    ".section .rodata\n"
    ".global _ld_bl_static_cfg_entry_start\n"
    "_ld_bl_static_cfg_entry_start:\n"
    ".global _ld_bl_static_cfg_entry_end\n"
    "_ld_bl_static_cfg_entry_end:\n"
);

