; kernel/isr.asm - Interrupt Service Routine assembly stubs
; Provides uniform stack frame for C exception handlers
;
; Each stub saves registers, calls the C handler, restores registers,
; cleans up the error code from the stack, and returns via IRET.

[bits 32]

; External C handler functions (defined in idt.c)
extern isr_handler_0
extern isr_handler_6
extern isr_handler_8
extern isr_handler_13
extern isr_handler_14

; External IRQ handler functions
extern irq_handler_0    ; defined in timer.c (PIT timer, IRQ0)
extern irq_handler_1    ; defined in keyboard.c (keyboard, IRQ1)

; ============================================================
; Macro: ISR_NOERRCODE
; For interrupts that DON'T push an error code (vectors 0, 6)
; Pushes a dummy error code (0) for uniform stack frame.
; ============================================================
%macro ISR_NOERRCODE 1
global isr%1
isr%1:
    push dword 0        ; Push dummy error code for uniform stack frame
    pushad              ; Save all general-purpose registers
    call isr_handler_%1 ; Call C handler
    popad               ; Restore registers
    add esp, 4          ; Pop dummy error code
    iret                ; Interrupt return
%endmacro

; ============================================================
; Macro: ISR_ERRCODE
; For interrupts that DO push an error code (vectors 8, 13, 14)
; CPU already pushed the error code onto the stack.
; ============================================================
%macro ISR_ERRCODE 1
global isr%1
isr%1:
    ; CPU already pushed error code
    pushad              ; Save all general-purpose registers
    call isr_handler_%1 ; Call C handler
    popad               ; Restore registers
    add esp, 4          ; Pop CPU-pushed error code
    iret                ; Interrupt return
%endmacro

; ============================================================
; Macro: IRQ_HANDLER
; For hardware interrupts (IRQs remapped to vectors 32+)
; No error code involved.
; ============================================================
%macro IRQ_HANDLER 2
global irq%1
irq%1:
    pushad              ; Save all general-purpose registers
    call irq_handler_%1 ; Call C handler
    popad               ; Restore registers
    iret                ; Interrupt return
%endmacro

; ============================================================
; Generate ISR stubs
; ============================================================

; Exceptions without CPU error code
ISR_NOERRCODE 0         ; Division by Zero
ISR_NOERRCODE 6         ; Invalid Opcode

; Exceptions with CPU error code
ISR_ERRCODE 8           ; Double Fault
ISR_ERRCODE 13          ; General Protection Fault

; ============================================================
; Dedicated Page Fault stub (vector 14)
; Passes CPU-pushed error_code as a C function argument to
; isr_handler_14(uint32_t error_code).
; Replaces the generic ISR_ERRCODE 14 macro invocation.
; ============================================================
global isr14
isr14:
    ; CPU already pushed error_code onto the stack
    pushad                      ; Save all general-purpose registers (8×4 = 32 bytes)
    mov eax, [esp + 32]        ; Extract error_code from stack (past pushad's 32 bytes)
    push eax                    ; Push error_code as argument for C handler
    call isr_handler_14         ; Call C handler: isr_handler_14(uint32_t error_code)
    add esp, 4                  ; Clean up the pushed argument
    popad                       ; Restore all general-purpose registers
    add esp, 4                  ; Pop the CPU-pushed error_code from stack
    iret                        ; Interrupt return

; ============================================================
; Generate IRQ stubs
; ============================================================

; IRQ0 = Timer (mapped to vector 32 = 32 + 0)
IRQ_HANDLER 0, 32

; IRQ1 = Keyboard (mapped to vector 33 = 32 + 1)
IRQ_HANDLER 1, 33
