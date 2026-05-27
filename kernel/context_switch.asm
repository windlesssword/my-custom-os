; kernel/context_switch.asm — 上下文切换核心
; void context_switch(uint32_t* old_esp_ptr, uint32_t new_esp)
;
; cdecl 调用约定:
;   [esp+4] = old_esp_ptr (第一个参数)
;   [esp+8] = new_esp     (第二个参数)
;
; 功能:
;   1. 保存 callee-saved 寄存器到当前栈
;   2. 保存当前 ESP 到 *old_esp_ptr
;   3. 加载 new_esp 到 ESP
;   4. 恢复 callee-saved 寄存器从新栈
;   5. ret (从新栈弹出返回地址)

[bits 32]
global context_switch

context_switch:
    ; 保存 callee-saved 寄存器 (cdecl: EBX, ESI, EDI, EBP)
    push ebx
    push esi
    push edi
    push ebp

    ; 此时栈布局 (从 ESP 向上):
    ;   [esp+0]  = saved EBP
    ;   [esp+4]  = saved EDI
    ;   [esp+8]  = saved ESI
    ;   [esp+12] = saved EBX
    ;   [esp+16] = return address (call 压入)
    ;   [esp+20] = old_esp_ptr (第一个参数)
    ;   [esp+24] = new_esp     (第二个参数)

    ; 保存当前 ESP 到 *old_esp_ptr
    mov eax, [esp+20]      ; eax = old_esp_ptr
    mov [eax], esp         ; *old_esp_ptr = current ESP

    ; 切换到新进程的栈
    mov eax, [esp+24]      ; eax = new_esp
    mov esp, eax           ; ESP = new_esp

    ; 从新栈恢复 callee-saved 寄存器
    pop ebp
    pop edi
    pop esi
    pop ebx

    ; ret: 从新栈弹出返回地址到 EIP
    ret
