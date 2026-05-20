#!/usr/bin/env python3
"""验证内核启动和 VGA 输出的调试脚本
用法：先启动 QEMU: qemu-system-i386 -fda os-image.img -s -S -display none -daemonize
     再运行: python3 test_boot.py
"""
import socket, time, sys

TIMEOUT = 3.0

s = socket.socket()
s.settimeout(TIMEOUT)
try:
    s.connect(('localhost', 1234))
except Exception as e:
    print(f"连接失败: {e}")
    sys.exit(1)

def recv_packet():
    data = b''
    try:
        while True:
            chunk = s.recv(4096)
            if not chunk: break
            data += chunk
    except socket.timeout:
        pass
    return data

def send_rsp(cmd, wait=1.0):
    chk = sum(ord(c) for c in cmd) % 256
    s.send(f'${cmd}#{chk:02x}'.encode())
    time.sleep(wait)
    return recv_packet()

def read_vga():
    """读取 VGA 内存前 42 字节（21 个字符），解析文本和颜色"""
    r = send_rsp('mB8000,2a', 0.5)
    vga_raw = r.decode(errors='replace') if isinstance(r, bytes) else r
    if '$' in vga_raw and '#' in vga_raw:
        hex_data = vga_raw[vga_raw.index('$')+1:vga_raw.rindex('#')]
        chars = []
        for i in range(0, len(hex_data)-3, 4):
            lo = int(hex_data[i:i+2], 16)
            hi = int(hex_data[i+2:i+4], 16)
            chars.append((chr(lo) if 32 <= lo < 127 else '.', hi))
        return chars
    return []

# 清空初始数据
recv_packet()
s.send(b'+')
time.sleep(0.2)

# 在 0x1000 设断点
r = send_rsp('Z0,1000,1', 0.5)
print(f"[1] 断点 0x1000: {'OK' if b'OK' in r else r}")

# continue 运行到断点
r = send_rsp('c', 2.5)
hit = b'T05' in r or b'T01' in r
print(f"[2] 到达 0x1000: {'YES ✅' if hit else 'NO - ' + str(r[:40])}")

if not hit:
    s.send(b'\x03')
    time.sleep(0.5)
    recv_packet()
    r = send_rsp('g', 0.5)
    raw = r[2:-4].decode(errors='replace') if len(r) > 6 else ''
    if len(raw) >= 72:
        eip_hex = raw[64:72]
        eip = int(eip_hex[6:8]+eip_hex[4:6]+eip_hex[2:4]+eip_hex[0:2], 16)
        print(f"   当前 EIP: 0x{eip:08X}")
    s.close()
    sys.exit(1)

# 删除断点
send_rsp('z0,1000,1', 0.3)

# 在 kernel_main 的 while(1) hlt 循环之前设断点
# kernel_main 的 sti 指令之后就是 hlt，找到 sti 的地址
# 用另一种方式：在 VGA buffer 地址 0xB8000 设内存写断点
# 当 clear_screen 第一次写 VGA 时触发
r = send_rsp('Z2,B8000,2', 0.5)  # 内存写断点
print(f"[3] VGA 写断点: {'OK' if b'OK' in r else '不支持，改用单步'}")

if b'OK' in r:
    # continue 到第一次 VGA 写入
    r = send_rsp('c', 2.0)
    hit2 = b'T05' in r or b'T02' in r or b'T' in r[:5]
    print(f"[4] VGA 写入触发: {'YES' if hit2 else 'NO - ' + str(r[:40])}")
    send_rsp('z2,B8000,2', 0.3)  # 删除内存断点

    # 继续运行让 kernel_main 完成（clear_screen + print_string）
    # 在 print_string 结束后设断点，用 kernel_main 的 idt_init 调用地址
    # 更简单：再 continue 一小段时间
    s.send(b'$c#63')
    time.sleep(0.5)
    s.send(b'\x03')
    time.sleep(0.5)
    recv_packet()
else:
    # 不支持内存断点，用 continue + 快速中断
    s.send(b'$c#63')
    time.sleep(0.3)
    s.send(b'\x03')
    time.sleep(0.5)
    recv_packet()

# 读取 VGA 内存
chars = read_vga()
if chars:
    text = ''.join(c for c, _ in chars)
    colors = set(hex(col) for _, col in chars if col != 0)
    print(f"[5] VGA 文本: '{text}'")
    print(f"    颜色值: {colors}")
    expected = "Welcome to CustomOS!"
    match = text.startswith(expected)
    print(f"    期望: '{expected}'")
    print(f"    匹配: {'YES ✅' if match else 'NO ❌'}")
    print(f"    颜色 0x0a (绿色): {'YES ✅' if '0xa' in colors else 'NO ❌'}")
else:
    print(f"[5] VGA 读取失败")

s.close()
print("\n验证完成")
