/* 전원이 켜진 뒤 가장 먼저 실행되는 코드. QEMU(-kernel)가 multiboot 규격으로 올려준다. */
.set MAGIC, 0x1BADB002
.set FLAGS, 0x3
.section .multiboot, "a"
.align 4
.long MAGIC, FLAGS, -(MAGIC + FLAGS)

.section .bss
.align 16
boot_stack: .skip 16384
boot_stack_top:

.section .data
.align 8
gdt: .quad 0, 0x00CF9A000000FFFF, 0x00CF92000000FFFF
gdt_ptr: .word . - gdt - 1
         .long gdt

.section .text
.global _start
_start:
    cli
    mov $boot_stack_top, %esp
    lgdt gdt_ptr
    ljmp $8, $1f
1:  mov $16, %ax
    mov %ax, %ds; mov %ax, %es; mov %ax, %ss; mov %ax, %fs; mov %ax, %gs
    call kernelMain
2:  hlt
    jmp 2b

/* void switchContext(uint32_t* saveEspTo, uint32_t newEsp) */
.global switchContext
switchContext:
    mov 4(%esp), %eax
    mov 8(%esp), %edx
    push %ebp; push %ebx; push %esi; push %edi
    mov %esp, (%eax)
    mov %edx, %esp
    pop %edi; pop %esi; pop %ebx; pop %ebp
    ret

.macro STUB n, err
stub\n:
    .if \err == 0
    push $0
    .endif
    push $\n
    jmp isrCommon
.endm
isrCommon:
    pusha
    cld
    push %esp
    call isrDispatch
    add $4, %esp
    popa
    add $8, %esp
    iret

.altmacro
.macro GEN n
    .if (\n == 8) || (\n == 10) || (\n == 11) || (\n == 12) || (\n == 13) || (\n == 14) || (\n == 17)
    STUB \n, 1
    .else
    STUB \n, 0
    .endif
.endm
.macro REF n
    .long stub\n
.endm
.set i, 0
.rept 48
    GEN %i
    .set i, i+1
.endr
.section .rodata
.global isrStubs
isrStubs:
.set i, 0
.rept 48
    REF %i
    .set i, i+1
.endr
.section .note.GNU-stack,"",@progbits
