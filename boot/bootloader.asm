; =============================================================================
; Custom OS Bootloader - Real Mode
; =============================================================================
; BIOS loads this code to 0x7C00 and begins execution in 16-bit Real Mode.
; This bootloader:
;   1. Initializes segment registers and stack
;   2. Saves the BIOS boot drive number
;   3. Loads the kernel from disk into memory at 0x1000
;   4. Switches to 32-bit Protected Mode and jumps to kernel at 0x1000
; =============================================================================

[org 0x7C00]
[bits 16]

boot_start:
    ; 1. Initialize segment registers to 0x0000 for flat addressing
    xor ax, ax
    mov ds, ax
    mov es, ax

    ; 2. Set up the stack: SS=0x0000, SP=0x9000
    ;    Stack grows downward from 0x9000, giving us safe stack space
    ;    below the bootloader at 0x7C00
    mov ss, ax
    mov sp, 0x9000

    ; 3. Save the boot drive number passed by BIOS in DL
    mov [BOOT_DRIVE], dl

    ; 4. Load kernel from disk into memory at 0x1000
    call load_kernel

    ; 5. Switch to Protected Mode and jump to kernel
    call switch_to_pm
    ; (execution never returns here)

; =============================================================================
; load_kernel - Read 15 sectors from disk starting at sector 2 into 0x1000
; Uses BIOS INT 0x13, AH=0x02 (Read Sectors)
; =============================================================================
load_kernel:
    mov ah, 0x02            ; BIOS function: read sectors
    mov al, 15              ; Number of sectors to read
    mov ch, 0               ; Cylinder 0
    mov cl, 2               ; Start from sector 2 (sector numbering starts at 1)
    mov dh, 0               ; Head 0
    mov dl, [BOOT_DRIVE]    ; Drive number (saved from BIOS)
    mov bx, 0x1000          ; ES:BX = destination buffer (ES=0x0000, BX=0x1000)
    int 0x13                ; Call BIOS disk interrupt

    jc disk_error           ; If carry flag is set, disk read failed
    ret

; =============================================================================
; disk_error - Display error message and halt
; Called when INT 0x13 returns with CF=1
; =============================================================================
disk_error:
    mov si, ERROR_MSG       ; Point SI to error message string
    call print_string_rm    ; Print the error message
    cli                     ; Disable interrupts
    hlt                     ; Halt the CPU

; =============================================================================
; print_string_rm - Print a null-terminated string in Real Mode
; Uses BIOS INT 0x10, AH=0x0E (Teletype Output)
; Input: SI = pointer to null-terminated string
; =============================================================================
print_string_rm:
    pusha                   ; Save all general-purpose registers
.loop:
    lodsb                   ; Load byte from [SI] into AL, increment SI
    or al, al              ; Test if AL is zero (null terminator)
    jz .done               ; If zero, we're done
    mov ah, 0x0E           ; BIOS teletype output function
    mov bh, 0x00           ; Page number 0
    int 0x10               ; Call BIOS video interrupt
    jmp .loop              ; Continue with next character
.done:
    popa                   ; Restore all registers
    ret

; =============================================================================
; switch_to_pm - Switch CPU from Real Mode to Protected Mode
; =============================================================================
switch_to_pm:
    ; 1. Load the Global Descriptor Table
    lgdt [gdt_descriptor]

    ; 2. Enable A20 address line via fast A20 gate (port 0x92)
    ;    This allows addressing memory beyond 1MB
    in al, 0x92
    or al, 0x02
    out 0x92, al

    ; 3. Disable interrupts - Real Mode interrupt handlers are invalid in PM
    cli

    ; 4. Set PE (Protection Enable) bit in CR0 to enter Protected Mode
    mov eax, cr0
    or eax, 0x1
    mov cr0, eax

    ; 5. Far jump to flush the CPU instruction pipeline and load CS with
    ;    the code segment selector (0x08 = offset of GDT code segment entry)
    jmp 0x08:pm_entry

; =============================================================================
; 32-bit Protected Mode Entry Point
; =============================================================================
[bits 32]
pm_entry:
    ; Set all data segment registers to the data segment selector
    ; 0x10 = offset of GDT data segment entry (entry 2, 8 bytes each)
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    ; Set up 32-bit stack at 0x90000
    mov esp, 0x90000

    ; Jump to kernel loaded at 0x1000
    ; Must use indirect absolute jump - direct 'jmp 0x1000' in 32-bit mode
    ; compiles to a near (relative) jump, which would jump to the wrong address
    ; since the bootloader code is at 0x7C00, not 0x0000.
    mov eax, 0x1000
    jmp eax

; =============================================================================
; GDT (Global Descriptor Table)
; =============================================================================
; The GDT defines memory segments for Protected Mode.
; Each entry is 8 bytes. We define 3 entries:
;   - Null descriptor (required by CPU, must be all zeros)
;   - Code segment (executable, readable, ring 0)
;   - Data segment (readable, writable, ring 0)
; Both code and data segments span the full 4GB address space (flat model).

[bits 16]

gdt_start:

; Null descriptor - 8 bytes of zeros (required as first GDT entry)
gdt_null:
    dd 0x0
    dd 0x0

; Code segment descriptor
; Base=0x00000000, Limit=0xFFFFF, Access=0x9A, Flags=0xC
; Access byte 0x9A: Present=1, DPL=00, S=1, Type=1010 (exec/read)
; Flags 0xC: Granularity=1 (4KB pages), D/B=1 (32-bit), L=0, AVL=0
gdt_code:
    dw 0xFFFF       ; Limit (bits 0-15)
    dw 0x0000       ; Base (bits 0-15)
    db 0x00         ; Base (bits 16-23)
    db 0x9A         ; Access byte
    db 0xCF         ; Flags (4 bits) + Limit (bits 16-19)
    db 0x00         ; Base (bits 24-31)

; Data segment descriptor
; Base=0x00000000, Limit=0xFFFFF, Access=0x92, Flags=0xC
; Access byte 0x92: Present=1, DPL=00, S=1, Type=0010 (read/write)
; Flags 0xC: Granularity=1 (4KB pages), D/B=1 (32-bit), L=0, AVL=0
gdt_data:
    dw 0xFFFF       ; Limit (bits 0-15)
    dw 0x0000       ; Base (bits 0-15)
    db 0x00         ; Base (bits 16-23)
    db 0x92         ; Access byte
    db 0xCF         ; Flags (4 bits) + Limit (bits 16-19)
    db 0x00         ; Base (bits 24-31)

gdt_end:

; GDT Descriptor (6 bytes: 2-byte limit + 4-byte base address)
; This structure is loaded by the LGDT instruction
gdt_descriptor:
    dw gdt_end - gdt_start - 1     ; Size of GDT minus 1 (23 bytes = 3*8-1)
    dd gdt_start                    ; Linear address of GDT

; =============================================================================
; Data Section
; =============================================================================
BOOT_DRIVE: db 0                        ; Storage for boot drive number
ERROR_MSG:  db "Disk read error!", 0    ; Error message string

; =============================================================================
; Boot Signature
; =============================================================================
; Pad the bootloader to exactly 510 bytes, then add the 0xAA55 magic number.
; BIOS checks for this signature to identify a bootable disk.
times 510 - ($ - $$) db 0
dw 0xAA55
