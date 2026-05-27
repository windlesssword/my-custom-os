# Custom OS Makefile
# Build system for educational x86 operating system

# Tool definitions
ASM = nasm
CC = i686-elf-gcc
LD = i686-elf-ld
QEMU = qemu-system-i386

# Compiler and linker flags
CFLAGS = -ffreestanding -m32 -nostdlib -nostdinc -fno-builtin -fno-stack-protector -Wall -Wextra
LDFLAGS = --oformat binary -Ttext 0x1000

# Source files
ASM_BOOT_SRC = boot/bootloader.asm
ASM_KERNEL_SRCS = kernel/kernel_entry.asm kernel/isr.asm kernel/context_switch.asm
C_SRCS = kernel/kernel.c kernel/idt.c kernel/pic.c kernel/keyboard.c kernel/pmm.c kernel/paging.c kernel/kheap.c kernel/process.c kernel/timer.c

# Object files
KERNEL_ENTRY_OBJ = kernel/kernel_entry.o
ISR_OBJ = kernel/isr.o
CONTEXT_SWITCH_OBJ = kernel/context_switch.o
C_OBJS = kernel/kernel.o kernel/idt.o kernel/pic.o kernel/keyboard.o kernel/pmm.o kernel/paging.o kernel/kheap.o kernel/process.o kernel/timer.o

# kernel_entry.o MUST be first in link order to ensure _start is at 0x1000
KERNEL_OBJS = $(KERNEL_ENTRY_OBJ) $(C_OBJS) $(CONTEXT_SWITCH_OBJ) $(ISR_OBJ)

# Output files
BOOTLOADER_BIN = boot/bootloader.bin
KERNEL_BIN = kernel/kernel.bin
OS_IMAGE = os-image.img

# Tool check - verify all required tools exist
REQUIRED_TOOLS = $(ASM) $(CC) $(LD) $(QEMU)

.PHONY: all run debug clean check-tools

all: check-tools $(OS_IMAGE)

# Check that all required tools are available
check-tools:
	@which $(ASM) > /dev/null 2>&1 || (echo "Error: $(ASM) not found in PATH. Please install NASM." && exit 1)
	@which $(CC) > /dev/null 2>&1 || (echo "Error: $(CC) not found in PATH. Please install the i686-elf cross-compiler." && exit 1)
	@which $(LD) > /dev/null 2>&1 || (echo "Error: $(LD) not found in PATH. Please install the i686-elf binutils." && exit 1)
	@which $(QEMU) > /dev/null 2>&1 || (echo "Error: $(QEMU) not found in PATH. Please install QEMU." && exit 1)

# Final disk image: bootloader + kernel concatenated
$(OS_IMAGE): $(BOOTLOADER_BIN) $(KERNEL_BIN)
	cat $(BOOTLOADER_BIN) $(KERNEL_BIN) > $(OS_IMAGE)

# Bootloader: assembled as flat binary
$(BOOTLOADER_BIN): $(ASM_BOOT_SRC)
	$(ASM) -f bin $< -o $@

# Kernel binary: link all kernel objects
$(KERNEL_BIN): $(KERNEL_OBJS)
	$(LD) $(LDFLAGS) -o $@ $^

# Kernel assembly files: assembled as ELF32 objects
kernel/kernel_entry.o: kernel/kernel_entry.asm
	$(ASM) -f elf32 $< -o $@

kernel/isr.o: kernel/isr.asm
	$(ASM) -f elf32 $< -o $@

kernel/context_switch.o: kernel/context_switch.asm
	$(ASM) -f elf32 $< -o $@

# C source files: compiled with cross-compiler
kernel/%.o: kernel/%.c
	$(CC) $(CFLAGS) -c $< -o $@

# Run the OS in QEMU
# Use -fda (floppy disk A) so BIOS passes DL=0x00 and uses floppy CHS geometry,
# which matches our bootloader's INT 0x13 parameters (cylinder 0, head 0, sector 2).
run: all
	$(QEMU) -fda $(OS_IMAGE)

# Debug the OS in QEMU (waits for GDB connection on port 1234)
debug: all
	$(QEMU) -s -S -fda $(OS_IMAGE) -display none

# Clean all generated files
clean:
	rm -f kernel/*.o boot/*.bin kernel/*.bin $(OS_IMAGE)
