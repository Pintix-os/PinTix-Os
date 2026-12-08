# Bootloader for PinTix img file
.intel_syntax noprefix
.code16
.global start16
start16:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    mov byte ptr [drive], dl
    sti
    in al, 0x92                  # A20
    or al, 2
    out 0x92, al
    mov word ptr [remain], KSECT
rd:                              # leer el kernel a 0x10000 en bloques de 64 sectores
    mov ax, word ptr [remain]
    test ax, ax
    jz rdone
    cmp ax, 64
    jbe 1f
    mov ax, 64
1:  mov word ptr [dap_cnt], ax
    mov si, offset dap
    mov dl, byte ptr [drive]
    mov ah, 0x42
    int 0x13
    jc fail
    mov ax, word ptr [dap_cnt]
    sub word ptr [remain], ax
    add word ptr [dap_lba], ax
    shl ax, 5
    add word ptr [dap_seg], ax
    jmp rd
rdone:
    cli
    lgdt [gdtr]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xEA             # jmp far 0x08:pm32
    .long pm32
    .word 0x08
fail:
    hlt
    jmp fail

.code32
pm32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov esp, 0x7C00
    mov esi, 0x10000
    mov edi, 0x100000
    mov ecx, KCOPY               # copiar kernel a 1 MB
    cld
    rep movsd
    mov ecx, KZERO               # poner a cero el .bss
    xor eax, eax
    rep stosd
    mov eax, KENTRY
    jmp eax

.align 8
gdt:
    .quad 0
    .quad 0x00CF9A000000FFFF
    .quad 0x00CF92000000FFFF
gdtr:
    .short gdtr - gdt - 1
    .long gdt
dap:      .byte 0x10, 0
dap_cnt:  .short 0
dap_off:  .short 0
dap_seg:  .short 0x1000
dap_lba:  .quad 1
remain:   .short 0
drive:    .byte 0
.org 510
.short 0xAA55
