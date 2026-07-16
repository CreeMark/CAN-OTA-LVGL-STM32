"""
USB 升级器 ISO-TP 透明桥接发送器

⚠️ 架构说明：
  本类不再实现 Ymodem 协议, 改为通过 USB 升级器 USART2 透传 CAN ISO-TP 帧.

链路: PC --串口--> USB升级器 --CAN--> ZET6主控

协议 (USART2):
  - OTA 触发: AF 00 01 FA (4 字节)
  - CAN 数据: CC DLC ID_LO ID_HI + DATA[0..3] + DATA[4..7] (12 字节, 3 个 4 字节块)
  - 接收:
      * 1 字节 0x43 'C' = OTA ACK, 可开始 ISO-TP 发送
      * 8 字节 CAN 帧 = 主控发来的 0x0B1 数据 (含 ISO-TP FC 帧)

ISO-TP 协议:
  - SF (单帧): 1 字节 PCI [0x0|DL] + 数据, 适用 payload ≤ 7 字节
  - FF (首帧): 2 字节 PCI [0x1|DL高] [DL低] + 6 字节数据, 适用 payload > 7 字节
  - CF (连续帧): 1 字节 PCI [0x2|SN] + 7 字节数据
  - FC (流控): 1 字节 PCI [0x3|FS] [BS] [STmin], 接收方对发送方的限速指令

应用层 payload 格式 (ZET6 iso_tp_server 解析):
  - 0xBF + offset(4) + size(4) + data(n) = 单包数据
  - 0xBE 0xAD 0xBE 0xEF 0x02 + total_size(4) = 传输结束
"""

import serial
import time
import struct

# CAN ID 常量
CAN_ID_OTA_SEND = 0x0B2  # PC→主控方向 (我们发, USB 升级器原样转发)
CAN_ID_OTA_RECV = 0x0B1  # 主控→PC方向 (主控发, USB 升级器透传给我们)
CAN_ID_CALL_OTA = 0x0B3
CAN_ID_CALL_OTA_ACK = 0x0D3

# ISO-TP PCI 类型
ISOTP_PCI_SINGLE = 0x00
ISOTP_PCI_FIRST = 0x10
ISOTP_PCI_CONSECUTIVE = 0x20
ISOTP_PCI_FLOW_CONTROL = 0x30

# ISO-TP 流控状态
PCI_FLOW_CONTINUE = 0x00
PCI_FLOW_WAIT = 0x01
PCI_FLOW_OVERFLOW = 0x02

# 应用层 0xBF 头单包数据大小
APP_CHUNK_SIZE = 64  # 每包 64 字节数据, payload = 9+64 = 73 字节 (需 ISO-TP 多帧)


class YmodemSender:
    """
    PC 端 OTA 发送器 (适配 USB 升级器透明桥接)
    保留 YmodemSender 类名以兼容 main.py 的引用
    """

    def __init__(self, serial_port, baud_rate=115200, timeout=5):
        self.ser = None
        self.ser_port = serial_port
        self.baud_rate = baud_rate
        self.ser_timeout = timeout
        self.log_callback = None
        self.progress_callback = None
        self.running = False

    def set_log_callback(self, callback):
        self.log_callback = callback

    def set_progress_callback(self, callback):
        self.progress_callback = callback

    def _log(self, msg):
        if self.log_callback:
            self.log_callback(msg)
        print(msg)

    def _update_progress(self, progress):
        if self.progress_callback:
            self.progress_callback(progress)

    # ============================================================
    # 串口连接管理
    # ============================================================
    def connect(self):
        """打开串口 (USART2 ↔ CH340 物理连接)"""
        try:
            self.ser = serial.Serial(
                port=self.ser_port,
                baudrate=self.baud_rate,
                bytesize=8,
                parity='N',
                stopbits=1,
                timeout=0.1,         # 短超时, 配合 50ms 阻塞读
                write_timeout=self.ser_timeout,
                rtscts=False,
                xonxoff=False,
                dsrdtr=False
            )
            time.sleep(0.1)
            self._log(f"[DIAG] 串口已打开: {self.ser_port} @ {self.baud_rate}")
            self._log(f"[DIAG]   bytesize=8, parity=N, stopbits=1")
            self._log(f"[DIAG]   timeout=0.1s, write_timeout={self.ser_timeout}s")
        except Exception as e:
            self._log(f"打开串口失败: {e}")
            raise

    def disconnect(self):
        if self.ser and self.ser.is_open:
            self.ser.close()
            self._log("串口已关闭")

    # ============================================================
    # USART2 字节收发原语
    # ============================================================
    def _send_bytes(self, data):
        """发送字节流 (强制 flush)"""
        self.ser.write(data)
        self.ser.flush()

    def _read_exact(self, count, timeout=2.0):
        """精确读取 count 字节, 超时返回 None"""
        old_timeout = self.ser.timeout
        self.ser.timeout = timeout
        try:
            data = b''
            start = time.time()
            while len(data) < count and (time.time() - start) < timeout:
                chunk = self.ser.read(count - len(data))
                if chunk:
                    data += chunk
                else:
                    break
            return data if len(data) == count else None
        finally:
            self.ser.timeout = old_timeout

    def _read_byte(self, timeout=1.0):
        """读 1 字节, 超时返回 None"""
        old_timeout = self.ser.timeout
        self.ser.timeout = timeout
        try:
            data = self.ser.read(1)
            return data[0] if data else None
        finally:
            self.ser.timeout = old_timeout

    def _drain(self):
        """清空接收缓冲区"""
        try:
            time.sleep(0.05)
            n = self.ser.in_waiting
            if n > 0:
                self.ser.read(n)
                self._log(f"[DIAG] 已清空接收缓冲 {n} 字节")
        except Exception:
            pass

    # ============================================================
    # USB 升级器协议: 透传 CAN 帧
    # ============================================================
    def _send_can_frame(self, can_id, data, dlc=8):
        """通过 USB 升级器发送 1 帧 CAN 帧 (12 字节协议包)"""
        assert dlc == 8 and len(data) == 8, f"CAN 帧必须是 8 字节, 实际 {len(data)}"
        pkt = bytearray(12)
        pkt[0] = 0xCC
        pkt[1] = dlc & 0xFF
        pkt[2] = can_id & 0xFF
        pkt[3] = (can_id >> 8) & 0xFF
        pkt[4:12] = data
        self._send_bytes(pkt)
        self._log(f"CAN→USB升级器: ID=0x{can_id:03X}, Data={data.hex()}")

    def _recv_can_frame(self, timeout=1.0):
        """从 USB 升级器接收 1 帧 CAN 帧 (8 字节, 0x0B1 方向)"""
        data = self._read_exact(8, timeout=timeout)
        if data is None:
            return None, None
        # 8 字节全是 CAN 数据, CAN ID 由 USB 升级器识别后从 USART2 原样发来
        # (USB 升级器不附加 ID 头, 因为它只透传 0x0B1 这一种 ID)
        return CAN_ID_OTA_RECV, bytes(data)

    # ============================================================
    # OTA 触发命令
    # ============================================================
    def send_ota_trigger(self, timeout=15.0):
        """
        发 OTA 触发命令 AF 00 01 FA
        等待 USB 升级器回 'C' (0x43)
        'C' 由 USB 升级器在收到 ZET6 的 0x0D3 ACK 后发出
        """
        self._log("发送 OTA 触发命令: AF 00 01 FA")
        self._send_bytes(bytes([0xAF, 0x00, 0x01, 0xFA]))

        start = time.time()
        while time.time() - start < timeout:
            b = self._read_byte(timeout=0.5)
            if b is None:
                continue
            if b == 0x43:  # 'C'
                self._log("收到 'C', 链路就绪, 开始 ISO-TP 传输")
                return True
            else:
                self._log(f"  收到字节: 0x{b:02X}")

        self._log(f"等待 'C' 超时 ({timeout}秒)")
        return False

    # ============================================================
    # ISO-TP 协议: 等待 FC 帧
    # ============================================================
    def _wait_flow_control(self, timeout=5.0):
        """等待收 ISO-TP 流控帧 (0x0B1, PCI 高 4 位 = 0x3)"""
        start = time.time()
        while time.time() - start < timeout:
            can_id, data = self._recv_can_frame(timeout=0.3)
            if data is None:
                continue
            pci = data[0] >> 4
            if pci == (ISOTP_PCI_FLOW_CONTROL >> 4):
                fs = data[0] & 0x0F
                bs = data[1]
                st_min_raw = data[2]
                # STmin 编码: 0x00-0x7F = ms, 0xF1-0xF9 = 100-900 μs
                if 0xF1 <= st_min_raw <= 0xF9:
                    st_min_ms = (st_min_raw - 0xF0) * 0.1  # 转换为 ms
                else:
                    st_min_ms = st_min_raw
                self._log(f"收到 FC 帧: FS=0x{fs:X}, BS={bs}, STmin={st_min_ms}ms")
                return fs, bs, st_min_ms
            else:
                self._log(f"  收到非 FC 帧 (PCI=0x{pci:X}, 忽略)")

        self._log("等待 FC 帧超时")
        return None, None, None

    # ============================================================
    # ISO-TP 协议: 发送
    # ============================================================
    def _isotp_send_single(self, payload):
        """发送 ISO-TP 单帧 (payload ≤ 7 字节)"""
        sf_dl = len(payload)
        frame = bytearray(8)
        frame[0] = ISOTP_PCI_SINGLE | (sf_dl & 0x0F)
        frame[1:1+sf_dl] = payload
        # 剩余字节默认 0
        self._send_can_frame(CAN_ID_OTA_SEND, bytes(frame), dlc=8)
        self._log(f"  ISO-TP SF 发送完成: {sf_dl} 字节")

    def _isotp_send_multi(self, payload):
        """发送 ISO-TP 多帧 (payload > 7 字节), 完整 FF+FC+CF 流程"""
        total_size = len(payload)

        # ===== 0. 清空串口缓冲区 =====
        # 因为 USB 升级器可能发了多个 'C' (主控重复 ACK 导致),
        # 这些 'C' 残留在缓冲区会干扰后续 FC 帧解析
        self._drain()

        # ===== 1. 发首帧 (FF) =====
        first_frame = bytearray(8)
        first_frame[0] = ISOTP_PCI_FIRST | ((total_size >> 8) & 0x0F)
        first_frame[1] = total_size & 0xFF
        first_frame[2:8] = payload[0:6]
        self._send_can_frame(CAN_ID_OTA_SEND, bytes(first_frame), dlc=8)
        self._log(f"  ISO-TP FF 发送: total={total_size} 字节")

        # ===== 2. 等待流控 (FC) =====
        fs, bs, st_min_ms = self._wait_flow_control(timeout=5.0)
        if fs is None:
            raise Exception("ISO-TP: FC 帧超时")
        if fs == PCI_FLOW_OVERFLOW:
            raise Exception("ISO-TP: 接收方报告缓冲区溢出")
        if fs == PCI_FLOW_WAIT:
            self._log("  FC 状态为 Wait, 等待后重试")
            time.sleep(0.1)
            fs, bs, st_min_ms = self._wait_flow_control(timeout=5.0)
            if fs is None or fs != PCI_FLOW_CONTINUE:
                raise Exception("ISO-TP: Wait 后仍无法继续")

        # BS=0 表示无限制, 用本地大值代替
        bs_remain = bs if bs > 0 else 0xFFFF
        self._log(f"  收到 FC 继续: BS={bs}, STmin={st_min_ms}ms")

        # ===== 3. 发连续帧 (CF) =====
        sn = 1
        offset = 6
        while offset < total_size:
            remaining = total_size - offset
            chunk_len = min(7, remaining)

            cf_frame = bytearray(8)
            cf_frame[0] = ISOTP_PCI_CONSECUTIVE | (sn & 0x0F)
            cf_frame[1:1+chunk_len] = payload[offset:offset+chunk_len]
            self._send_can_frame(CAN_ID_OTA_SEND, bytes(cf_frame), dlc=8)

            offset += chunk_len
            sn = (sn + 1) & 0x0F
            bs_remain -= 1

            progress = min(95, int((offset / total_size) * 100))
            self._update_progress(progress)

            # STmin 间隔
            if st_min_ms > 0 and st_min_ms <= 127:
                time.sleep(st_min_ms / 1000.0)

            # BS 限制: 发完一批后等下一个 FC
            if bs_remain == 0 and offset < total_size:
                self._log(f"  已发完 {bs} 帧 CF, 等待下一个 FC")
                fs2, bs2, st_min2 = self._wait_flow_control(timeout=5.0)
                if fs2 is None or fs2 != PCI_FLOW_CONTINUE:
                    raise Exception("ISO-TP: 中间 FC 异常")
                bs_remain = bs2 if bs2 > 0 else 0xFFFF
                st_min_ms = st_min2

        self._log(f"  ISO-TP 多帧发送完成: {total_size} 字节")

    def isotp_send(self, payload):
        """ISO-TP 发送入口: 自动选 SF 或 FF+CF"""
        if len(payload) <= 7:
            self._isotp_send_single(payload)
        else:
            self._isotp_send_multi(payload)

    # ============================================================
    # 应用层: 0xBF 头数据包
    # ============================================================
    def _send_data_packet(self, offset, data):
        """
        发送一个 0xBF 头数据包
        payload = 0xBF + offset(4) + size(4) + data(n)
        """
        pack_size = len(data)
        payload = bytearray(9 + pack_size)
        payload[0] = 0xBF
        struct.pack_into('>I', payload, 1, offset)        # offset 大端
        struct.pack_into('>I', payload, 5, pack_size)     # size 大端
        payload[9:9+pack_size] = data
        self.isotp_send(bytes(payload))

    def _send_end_packet(self, total_size):
        """
        发送 OTA 结束命令
        payload = 0xBE 0xAD 0xBE 0xEF 0x02 + total_size(4)
        """
        payload = bytearray(9)
        payload[0] = 0xBE
        payload[1] = 0xAD
        payload[2] = 0xBE
        payload[3] = 0xEF
        payload[4] = 0x02
        struct.pack_into('>I', payload, 5, total_size)
        self.isotp_send(bytes(payload))

    # ============================================================
    # 主入口: 发送文件
    # ============================================================
    def send_file(self, file_path):
        """
        完整 OTA 流程:
          1. 发 OTA 触发 → 等 'C'
          2. 分片读文件 → 每个 0xBF 头包 → ISO-TP 发送
          3. 发结束命令
        """
        try:
            with open(file_path, 'rb') as f:
                file_data = f.read()
        except Exception as e:
            self._log(f"打开文件失败: {e}")
            return False

        file_size = len(file_data)
        file_name = file_path.replace('\\', '/').split('/')[-1]
        self._log(f"文件: {file_name}, 大小: {file_size} 字节")

        self.running = True

        # 清空接收缓冲, 避免残留数据干扰
        self._drain()

        # ===== 1. OTA 触发 =====
        if not self.send_ota_trigger():
            self._log("OTA 触发失败, 终止")
            return False

        # ===== 2. 分片发送数据 =====
        offset = 0
        pkt_num = 0
        total_pkts = (file_size + APP_CHUNK_SIZE - 1) // APP_CHUNK_SIZE

        while offset < file_size:
            if not self.running:
                self._log("用户中止")
                return False

            chunk = file_data[offset:offset+APP_CHUNK_SIZE]
            self._log(f"发送数据 [{pkt_num+1}/{total_pkts}]: offset={offset}, size={len(chunk)}")
            try:
                self._send_data_packet(offset, chunk)
            except Exception as e:
                self._log(f"数据包发送失败: {e}")
                return False

            offset += len(chunk)
            pkt_num += 1
            self._update_progress(min(95, int(offset * 100 / file_size)))

        # ===== 3. 发结束命令 =====
        self._log(f"发送 OTA 结束命令: total_size={file_size}")
        try:
            self._send_end_packet(file_size)
        except Exception as e:
            self._log(f"结束命令发送失败: {e}")
            return False

        self._update_progress(100)
        self._log("OTA 传输完成!")
        return True

    def abort(self):
        """用户中止"""
        self.running = False
        self._log("用户请求中止")
