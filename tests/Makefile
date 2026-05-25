# Tests Makefile - Host-side property-based tests using theft library
#
# Usage:
#   make              - Build and run all tests
#   make test_pmm     - Build PMM tests
#   make test_paging  - Build Paging tests
#   make test_integration - Build integration tests
#   make run          - Run all tests
#   make clean        - Remove build artifacts

CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -g -DTESTING -Ilib -I../kernel
LDFLAGS = -Llib -ltheft -lm

# Source files
PMM_SRC = ../kernel/pmm.c
PAGING_SRC = ../kernel/paging.c
KHEAP_SRC = ../kernel/kheap.c
KERNEL_SRC = ../kernel/kernel.c
IDT_SRC = ../kernel/idt.c
TEST_PMM_SRC = test_pmm.c
TEST_PAGING_SRC = test_paging.c
TEST_KHEAP_SRC = test_kheap.c
TEST_INTEGRATION_SRC = test_integration.c
TEST_PAGE_FAULT_SRC = test_page_fault.c
TEST_PRINT_HEX_SRC = test_print_hex.c

# Targets
TEST_PMM_BIN = test_pmm
TEST_PAGING_BIN = test_paging
TEST_KHEAP_BIN = test_kheap
TEST_INTEGRATION_BIN = test_integration
TEST_PAGE_FAULT_BIN = test_page_fault
TEST_PRINT_HEX_BIN = test_print_hex

.PHONY: all run clean

all: $(TEST_PMM_BIN) $(TEST_PAGING_BIN) $(TEST_KHEAP_BIN) $(TEST_INTEGRATION_BIN) $(TEST_PAGE_FAULT_BIN) $(TEST_PRINT_HEX_BIN)
	@echo "All tests built successfully."

$(TEST_PMM_BIN): $(TEST_PMM_SRC) $(PMM_SRC)
	$(CC) $(CFLAGS) -o $@ $(TEST_PMM_SRC) $(PMM_SRC) $(LDFLAGS)

$(TEST_PAGING_BIN): $(TEST_PAGING_SRC) $(PAGING_SRC) $(PMM_SRC)
	$(CC) $(CFLAGS) -o $@ $(TEST_PAGING_SRC) $(PAGING_SRC) $(PMM_SRC) $(LDFLAGS)

$(TEST_KHEAP_BIN): $(TEST_KHEAP_SRC) $(KHEAP_SRC) $(PMM_SRC) $(PAGING_SRC)
	$(CC) $(CFLAGS) -o $@ $(TEST_KHEAP_SRC) $(KHEAP_SRC) $(PMM_SRC) $(PAGING_SRC) $(LDFLAGS)

$(TEST_INTEGRATION_BIN): $(TEST_INTEGRATION_SRC) $(PMM_SRC) $(PAGING_SRC) $(KHEAP_SRC) $(KERNEL_SRC)
	$(CC) $(CFLAGS) -o $@ $(TEST_INTEGRATION_SRC) $(PMM_SRC) $(PAGING_SRC) $(KHEAP_SRC) $(KERNEL_SRC) $(LDFLAGS)

$(TEST_PAGE_FAULT_BIN): $(TEST_PAGE_FAULT_SRC) $(IDT_SRC) $(KERNEL_SRC) $(PMM_SRC) $(PAGING_SRC) $(KHEAP_SRC)
	$(CC) $(CFLAGS) -o $@ $(TEST_PAGE_FAULT_SRC) $(IDT_SRC) $(KERNEL_SRC) $(PMM_SRC) $(PAGING_SRC) $(KHEAP_SRC) $(LDFLAGS)

$(TEST_PRINT_HEX_BIN): $(TEST_PRINT_HEX_SRC) $(IDT_SRC) $(KERNEL_SRC) $(PMM_SRC) $(PAGING_SRC) $(KHEAP_SRC)
	$(CC) $(CFLAGS) -o $@ $(TEST_PRINT_HEX_SRC) $(IDT_SRC) $(KERNEL_SRC) $(PMM_SRC) $(PAGING_SRC) $(KHEAP_SRC) $(LDFLAGS)

run: all
	@echo "=== Running PMM tests ==="
	./$(TEST_PMM_BIN)
	@echo ""
	@echo "=== Running Paging tests ==="
	./$(TEST_PAGING_BIN)
	@echo ""
	@echo "=== Running Heap tests ==="
	./$(TEST_KHEAP_BIN)
	@echo ""
	@echo "=== Running Integration tests ==="
	./$(TEST_INTEGRATION_BIN)
	@echo ""
	@echo "=== Running Page Fault tests ==="
	./$(TEST_PAGE_FAULT_BIN)
	@echo ""
	@echo "=== Running print_hex tests ==="
	./$(TEST_PRINT_HEX_BIN)

clean:
	rm -f $(TEST_PMM_BIN) $(TEST_PAGING_BIN) $(TEST_KHEAP_BIN) $(TEST_INTEGRATION_BIN) $(TEST_PAGE_FAULT_BIN) $(TEST_PRINT_HEX_BIN)
