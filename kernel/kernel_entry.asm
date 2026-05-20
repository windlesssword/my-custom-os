[bits 32]
[extern kernel_main]

global _start
_start:
    call kernel_main
    ; kernel_main 不应返回，但以防万一：
    cli
    hlt
