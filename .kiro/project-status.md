# 项目执行状态

> 自动维护的项目状态文件，记录开发流程的关键节点。

## 当前阶段

- **阶段**: 阶段四（进程管理）实现并验证完成
- **最后更新**: 2026-05-27

## 里程碑

| 里程碑 | 状态 | 日期 |
|--------|------|------|
| 需求文档完成 | ✅ 完成 | 2026-05-19 |
| 技术设计完成 | ✅ 完成 | 2026-05-19 |
| 任务列表生成 | ✅ 完成 | 2026-05-19 |
| 阶段一实现（Bootloader + 保护模式切换） | ✅ 完成 | 2026-05-20 |
| 阶段二实现（内核基础：VGA/IDT/PIC/键盘） | ✅ 完成 | 2026-05-20 |
| **🎉 Checkpoint 3/5 验证通过（GDB + VGA 内存验证）** | ✅ 完成 | 2026-05-20 |
| 阶段三实现（内存管理） | ✅ 完成 | 2026-05-25 |
| **🎉 阶段三 Final Checkpoint 通过（编译+测试+代码审查）** | ✅ 完成 | 2026-05-25 |
| 阶段三 QEMU 手动验证 | ✅ 完成 | 2026-05-27 |
| 阶段四实现（进程管理） | ✅ 完成 | 2026-05-27 |
| **🎉 阶段四 QEMU 验证通过（A/B 交替输出，多任务工作）** | ✅ 完成 | 2026-05-27 |
| 阶段五实现（文件系统） | ⬜ 待开始 | - |
| 阶段六实现（用户空间/Shell） | ⬜ 待开始 | - |

## 已验证的验收标准

| 验收项 | 结果 | 验证方式 |
|--------|------|---------|
| 编译零错误，生成 os-image.img | ✅ | make clean && make |
| Bootloader 512字节 + 0x55AA 魔数 | ✅ | 静态分析 |
| 内核到达 0x1000（保护模式跳转正确） | ✅ | GDB RSP 断点 |
| VGA 显示 "Welcome to CustomOS!" | ✅ | GDB 读取 0xB8000 内存 |
| 颜色 0x0A（亮绿色） | ✅ | GDB 读取 0xB8000 内存 |
| Checkpoint 10（键盘交互） | ✅ | make run + 打字（用户手动确认） |
| 阶段三：编译零错误 | ✅ | make clean && make |
| 阶段三：PMM 属性测试（4个，200次/个） | ✅ | 主机端 theft 库 |
| 阶段三：Paging 属性测试（3个，200次/个） | ✅ | 主机端 theft 库 |
| 阶段三：Heap 属性测试（3个，200次/个） | ✅ | 主机端 theft 库 |
| 阶段三：Page Fault + print_hex 测试（2个） | ✅ | 主机端 theft 库 |
| 阶段三：集成自检逻辑测试 | ✅ | 主机端单元测试 |
| 阶段三：QEMU 显示 "PMM: 2560 free frames" | ✅ | make run（用户手动确认） |
| 阶段三：QEMU 显示 "Memory test passed!" | ✅ | make run（用户手动确认） |
| 阶段四：编译零错误 | ✅ | make clean && make |
| 阶段四：Process 单元测试（6个） | ✅ | 主机端 gcc |
| 阶段四：Timer 单元测试（3个） | ✅ | 主机端 gcc |
| 阶段四：QEMU A/B 交替输出 | ✅ | make run（用户手动确认） |

## 决策记录

| 日期 | 决策 | 原因 |
|------|------|------|
| 2026-05-19 | 使用 NASM + C (i686-elf-gcc) | 汇编控制底层，C 写内核逻辑 |
| 2026-05-19 | 目标平台 x86 32位 | 教育目的，资料丰富 |
| 2026-05-19 | 使用 QEMU 测试 | 无需真实硬件，快速迭代 |
| 2026-05-20 | Makefile 改用 -fda 软盘模式 | -drive format=raw 硬盘模式下 CHS 参数不匹配，导致磁盘读取失败 |
| 2026-05-25 | kheap block_header 使用 offset 而非指针 | 64-bit 测试主机上指针截断导致段错误，改用 uint32_t offset 从 heap base 计算 |
| 2026-05-27 | 新进程入口需要手动 sti | context_switch 的 ret 不经过 iret，不会恢复 EFLAGS 中的 IF 标志 |

## Bug 修复记录

| 日期 | Bug | 根因 | 修复 |
|------|-----|------|------|
| 2026-05-20 | 内核无法到达 0x1000，QEMU 重启循环 | `jmp 0x1000` 在 32-bit 保护模式下编译为近跳转（E9 相对偏移），跳到错误地址触发三重故障 | 改为 `mov eax, 0x1000 / jmp eax` 绝对跳转 |
| 2026-05-27 | 新进程只打印 A 不切换 | context_switch 通过 ret 跳转到 entry_point 时 IF=0（中断禁用），定时器无法再触发 | 在新进程入口加 `sti` 手动启用中断 |

## 变更历史

- 2026-05-19: 项目启动，完成需求文档（7个需求，覆盖阶段一和阶段二）
- 2026-05-19: 完成技术设计文档和任务列表
- 2026-05-19: 完成所有核心代码文件编写（bootloader/kernel/idt/pic/keyboard）
- 2026-05-20: 修复两个关键 bug（保护模式跳转 + QEMU 磁盘模式）
- 2026-05-20: GDB 自动化验证通过 Checkpoint 3 和 5，VGA 输出确认正确
- 2026-05-20: 建立调试基础设施（test_vga.py GDB RSP 验证脚本）
- 2026-05-25: 阶段三内存管理 spec 完成（需求6个 + 设计文档 + 任务32个）
- 2026-05-25: PMM 实现完成，4个属性测试全部通过
- 2026-05-25: Paging 实现完成（identity mapping + 动态映射），3个属性测试通过
- 2026-05-25: Page Fault handler 增强（CR2 读取 + error code 解析 + print_hex）
- 2026-05-25: Kernel Heap 实现完成（kmalloc/kfree + forward/backward merge），修复 ARM64 指针截断 bug
- 2026-05-25: 集成完成（kernel_main 新初始化顺序 + 诊断输出 + 自检）
- 2026-05-25: Final Checkpoint 通过：编译零错误，12个属性测试全部通过，代码审查符合需求
- 2026-05-25: 用户手动 QEMU 自测通过
- 2026-05-27: 阶段四进程管理 spec 完成（需求7个 + 设计文档 + 任务24个）
- 2026-05-27: PCB/process_init/create_process/schedule 实现完成，6个单元测试通过
- 2026-05-27: PIT timer 实现完成（100Hz），3个单元测试通过
- 2026-05-27: context_switch.asm 实现（NASM，cdecl，callee-saved 寄存器）
- 2026-05-27: IRQ0 stub 添加到 isr.asm（pushad/call/popad/iret）
- 2026-05-27: kernel_main 集成（process_init → create A/B → timer_init → sti）
- 2026-05-27: 修复新进程中断禁用 bug（entry_point 入口需要 sti）
- 2026-05-27: QEMU 验证通过：A/B 交替输出，多任务正常工作
