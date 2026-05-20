#!/usr/bin/env python3
"""
最终验证脚本：在 print_string 返回后读取 VGA 内存。
断点设在 kernel_main+0x194 (print_string 调用返回后的 add esp,8)
"""
import socket, time, sys

TIMEOUT = 2.0

# kernel_entry.o = 7 bytes, kernel.o 从 0x1007 开始
# kernel_main 在 kernel.o offset 0x17d → 实际地址 0x1007+0x17d = 0x1184
# print_string 返回后 (add esp,8) 在 kernel.o offset 0x194 → 0x1007+0x194 = 0x119B
ADDR_AFTER_PRINT = 0x1007 + 0x194  # = 0x119B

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

def send_rsp(cmd, wait=0.5):
    chk = sum(ord(c) for c in cmd) % 256
    s.send(f'${cmd}#{chk:02x}'.encode())
    time.sleep(wait)
    return recv_packet()

def wait_for_break(timeout_s=5.0):
    s.send(b'$c#63')
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        time.sleep(0.3)
        data = recv_packet()
        if b'T' in data and len(data) > 2:
            return True, data
    return False, b''

def read_vga_text(n_chars=21):
    r = send_rsp(f'mB8000,{n_chars*2:x}', 0.5)
    raw = r.decode(errors='replace') if isinstance(r, bytes) else r
    if '$' in raw and '#' in raw:
        hex_data = raw[raw.index('$')+1:raw.rindex('#')]
        chars = []
        for i in range(0, len(hex_data)-3, 4):
            lo = int(hex_data[i:i+2], 16)
            hi = int(hex_data[i+2:i+4], 16)
            chars.append((chr(lo) if 32 <= lo < 127 else '.', hi))
        return chars
    return []

# 初始化
recv_packet()
s.send(b'+')
time.sleep(0.2)

print(f"断点地址: 0x{ADDR_AFTER_PRINT:04X} (print_string 返回后)")

# 设断点
r = send_rsp(f'Z0,{ADDR_AFTER_PRINT:x},1', 0.5)
print(f"[1] 设断点: {'OK' if b'OK' in r else r}")

# 等待断点触发（最多 5s）
print("[2] 等待 print_string 完成...")
hit, data = wait_for_break(5.0)
print(f"    {'到达 ✅' if hit else '超时 ❌'}")

if not hit:
    s.close()
    sys.exit(1)

# 删除断点
send_rsp(f'z0,{ADDR_AFTER_PRINT:x},1', 0.3)

# 此时 print_string("Welcome to CustomOS!", 0x0A) 已经执行完毕
# 直接读取 VGA 内存
chars = read_vga_text(21)
if chars:
    text = ''.join(c for c, _ in chars)
    colors = set(hex(col) for _, col in chars if col != 0)
    print(f"\n[3] VGA 文本: '{text}'")
    print(f"    颜色值: {colors}")
    expected = "Welcome to CustomOS!"
    match = text.startswith(expected)
    print(f"    期望: '{expected}'")
    print(f"    匹配: {'YES ✅' if match else 'NO ❌'}")
    print(f"    颜色 0x0a (绿色): {'YES ✅' if '0xa' in colors else 'NO ❌'}")
    
    # Checkpoint 5 验收标准
    print(f"\n=== Checkpoint 5 验收 ===")
    print(f"  内核到达 0x1000:          YES ✅")
    print(f"  显示欢迎信息:             {'YES ✅' if match else 'NO ❌'}")
    print(f"  颜色正确 (0x0A 绿色):     {'YES ✅' if '0xa' in colors else 'NO ❌'}")
else:
    print(f"\n[3] VGA 读取失败")

s.close()
print("\n验证完成")
