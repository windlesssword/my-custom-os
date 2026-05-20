#!/usr/bin/env python3
"""
验证内核启动：在 clear_screen 和 print_string 处设断点，
用轮询方式等待断点触发，避免 continue 阻塞。
"""
import socket, time, sys

TIMEOUT = 2.0

# 函数地址（kernel_entry.o = 7字节，kernel.o 从 0x1007 开始）
ADDR_CLEAR_SCREEN  = 0x1007        # clear_screen offset=0x00
ADDR_PRINT_STRING  = 0x1007+0x14f  # print_string offset=0x14f = 0x1156
ADDR_KERNEL_MAIN   = 0x1007+0x17d  # kernel_main offset=0x17d = 0x1184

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
    """轮询等待断点触发，返回是否触发"""
    s.send(b'$c#63')
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        time.sleep(0.3)
        data = recv_packet()
        if b'T05' in data or b'T01' in data or b'T02' in data:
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

print(f"函数地址:")
print(f"  clear_screen  = 0x{ADDR_CLEAR_SCREEN:04X}")
print(f"  print_string  = 0x{ADDR_PRINT_STRING:04X}")
print(f"  kernel_main   = 0x{ADDR_KERNEL_MAIN:04X}")

# 设断点在 kernel_main
r = send_rsp(f'Z0,{ADDR_KERNEL_MAIN:x},1', 0.5)
print(f"\n[1] 断点 kernel_main (0x{ADDR_KERNEL_MAIN:04X}): {'OK' if b'OK' in r else r}")

# 等待到达 kernel_main（最多 5s）
print("[2] 等待到达 kernel_main...")
hit, data = wait_for_break(5.0)
print(f"    {'到达 ✅' if hit else '超时 ❌'}")
if not hit:
    s.close()
    sys.exit(1)

# 删除断点
send_rsp(f'z0,{ADDR_KERNEL_MAIN:x},1', 0.3)

# 设断点在 print_string（clear_screen 之后调用）
r = send_rsp(f'Z0,{ADDR_PRINT_STRING:x},1', 0.5)
print(f"[3] 断点 print_string (0x{ADDR_PRINT_STRING:04X}): {'OK' if b'OK' in r else r}")

# 等待到达 print_string（最多 3s，clear_screen 很快）
print("[4] 等待 print_string 调用...")
hit, data = wait_for_break(3.0)
print(f"    {'到达 ✅' if hit else '超时 ❌'}")

# 删除断点
send_rsp(f'z0,{ADDR_PRINT_STRING:x},1', 0.3)

if hit:
    # 批量发送单步命令，不等待每步响应
    # 发送 50 个单步命令，然后等待所有响应
    print("[5] 单步执行 print_string (批量)...")
    step_cmd = b'$s#73'
    for _ in range(50):
        s.send(step_cmd)
    time.sleep(3.0)  # 等待所有步骤完成
    recv_packet()    # 清空响应
    print("    完成")

# 读取 VGA 内容
chars = read_vga_text(21)
if chars:
    text = ''.join(c for c, _ in chars)
    colors = set(hex(col) for _, col in chars if col != 0)
    print(f"\n[6] VGA 文本: '{text}'")
    print(f"    颜色值: {colors}")
    expected = "Welcome to CustomOS!"
    match = text.startswith(expected)
    print(f"    期望: '{expected}'")
    print(f"    匹配: {'YES ✅' if match else 'NO ❌'}")
    print(f"    颜色 0x0a (绿色): {'YES ✅' if '0xa' in colors else 'NO ❌'}")
else:
    print(f"\n[6] VGA 读取失败")

s.close()
print("\n验证完成")
