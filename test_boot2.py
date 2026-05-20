#!/usr/bin/env python3
"""
验证内核启动：用单步执行避免 continue 阻塞问题。
在 0x1000 断点触发后，单步执行直到 VGA 内存有内容。
"""
import socket, time, sys

TIMEOUT = 2.0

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

def read_vga_first_char():
    """读取 VGA 第一个字符（2字节）"""
    r = send_rsp('mB8000,2', 0.3)
    raw = r.decode(errors='replace') if isinstance(r, bytes) else r
    if '$' in raw and '#' in raw:
        hex_data = raw[raw.index('$')+1:raw.rindex('#')]
        if len(hex_data) >= 4:
            lo = int(hex_data[0:2], 16)
            hi = int(hex_data[2:4], 16)
            return lo, hi
    return 0, 0

def read_vga_text(n_chars=21):
    """读取 VGA 前 n_chars 个字符"""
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

# 设断点在 0x1000
r = send_rsp('Z0,1000,1', 0.5)
print(f"[1] 断点 0x1000: {'OK' if b'OK' in r else r}")

# continue 到断点（bootloader 执行时间约 1-2s）
print("[2] 等待到达 0x1000 (最多 5s)...")
s.send(b'$c#63')
# 轮询等待断点触发，最多 5s
for i in range(10):
    time.sleep(0.5)
    data = recv_packet()
    if b'T05' in data or b'T01' in data:
        print(f"    到达 0x1000 ✅ (等待了 {(i+1)*0.5:.1f}s)")
        break
    if i == 9:
        print("    超时：未到达 0x1000 ❌")
        s.close()
        sys.exit(1)

# 删除断点
send_rsp('z0,1000,1', 0.3)

# 单步执行，每 50 步检查一次 VGA 内存
# kernel_main 的 clear_screen 会写 VGA，之后 print_string 写欢迎信息
print("[3] 单步执行，等待 VGA 写入...")
steps = 0
max_steps = 5000
vga_written = False

for batch in range(max_steps // 50):
    # 执行 50 步
    for _ in range(50):
        s.send(b'$s#73')  # single step
        time.sleep(0.01)
        recv_packet()
        steps += 1

    # 检查 VGA 第一个字符
    char, color = read_vga_first_char()
    if char != 0 and char != 0x20:  # 非空、非空格
        vga_written = True
        print(f"    VGA 有内容！步数={steps}, 第一字符='{chr(char) if 32<=char<127 else hex(char)}' 颜色=0x{color:02x}")
        break
    elif char == 0x20 and color != 0:  # 空格但有颜色（clear_screen 后）
        # 继续执行等待 print_string
        pass

    if steps % 500 == 0:
        print(f"    已执行 {steps} 步，VGA[0]=(0x{char:02x}, 0x{color:02x})")

if not vga_written:
    print(f"    {max_steps} 步后 VGA 仍无内容")

# 再执行一些步骤让 print_string 完成
if vga_written:
    for _ in range(200):
        s.send(b'$s#73')
        time.sleep(0.005)
        recv_packet()

# 读取完整 VGA 内容
chars = read_vga_text(21)
if chars:
    text = ''.join(c for c, _ in chars)
    colors = set(hex(col) for _, col in chars if col != 0)
    print(f"\n[4] VGA 文本: '{text}'")
    print(f"    颜色值: {colors}")
    expected = "Welcome to CustomOS!"
    match = text.startswith(expected)
    print(f"    期望: '{expected}'")
    print(f"    匹配: {'YES ✅' if match else 'NO ❌'}")
    print(f"    颜色 0x0a (绿色): {'YES ✅' if '0xa' in colors else 'NO ❌'}")

s.close()
print("\n验证完成")
