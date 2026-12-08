.intel_syntax noprefix
.section .multiboot, "a"
.align 8
mb_start:
    .long 0xE85250D6
    .long 0
    .long mb_end - mb_start
    .long -(0xE85250D6 + 0 + (mb_end - mb_start))
    .short 0
    .short 0
    .long 8
mb_end:

.section .bss
.align 4096
pml4: .skip 4096
pdpt: .skip 4096
pd:   .skip 4096
stack_bottom: .skip 16384
stack_top:

.section .rodata
.align 8
gdt64:
    .quad 0
    .quad 0x00209A0000000000
    .quad 0x0000920000000000
gdt64_ptr:
    .short gdt64_ptr - gdt64 - 1
    .quad gdt64

.section .text
.global _start
.code32
_start:
    mov esp, offset stack_top
    mov eax, offset pdpt
    or eax, 3
    mov [pml4], eax
    mov eax, offset pd
    or eax, 3
    mov [pdpt], eax
    xor ecx, ecx
1:
    mov eax, 0x200000
    mul ecx
    or eax, 0x83
    mov [pd + ecx*8], eax
    inc ecx
    cmp ecx, 512
    jne 1b
    mov eax, offset pml4
    mov cr3, eax
    mov eax, cr4
    or eax, 0x20
    mov cr4, eax
    mov ecx, 0xC0000080
    rdmsr
    or eax, 0x100
    wrmsr
    mov eax, cr0
    or eax, 0x80000000
    mov cr0, eax
    lgdt [gdt64_ptr]
    ljmp 0x08, offset long_mode

.code64
long_mode:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor ax, ax
    mov fs, ax
    mov gs, ax
    mov rsp, offset stack_top
    call kmain
2:  hlt
    jmp 2b
