import can
import time

CAN_ID_OTA_RECV = 0x0B1
CAN_ID_OTA_SEND = 0x0B2
CAN_ID_CALL_OTA = 0x0B3
CAN_ID_CALL_OTA_ACK = 0x0D3

ISOTP_PCI_SINGLE = 0x00
ISOTP_PCI_FIRST = 0x10
ISOTP_PCI_CONSECUTIVE = 0x20
ISOTP_PCI_FLOW_CONTROL = 0x30

PCI_FLOW_CONTINUE = 0x00
PCI_FLOW_WAIT = 0x01
PCI_FLOW_OVERFLOW = 0x02

DEFAULT_BLOCK_SIZE = 8
DEFAULT_ST_MIN = 10


class IsoTpSender:
    def __init__(self, interface='can0', channel=None, bitrate=250000):
        self.bus = None
        self.interface = interface
        self.channel = channel
        self.bitrate = bitrate
        self.log_callback = None
        self.progress_callback = None
        self.running = False
        self.received_data = []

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

    def connect(self):
        try:
            if self.channel:
                self.bus = can.interface.Bus(
                    channel=self.channel,
                    interface=self.interface,
                    bitrate=self.bitrate,
                    receive_own_messages=False
                )
            else:
                self.bus = can.interface.Bus(
                    interface=self.interface,
                    bitrate=self.bitrate,
                    receive_own_messages=False
                )
            self._log(f"CAN总线已连接: {self.interface} {self.channel if self.channel else ''} @ {self.bitrate}")
            return True
        except Exception as e:
            self._log(f"CAN连接失败: {str(e)}")
            return False

    def disconnect(self):
        if self.bus:
            self.bus.shutdown()
            self.bus = None
            self._log("CAN总线已关闭")

    def _send_can_message(self, can_id, data):
        if len(data) > 8:
            data = data[:8]
        msg = can.Message(
            arbitration_id=can_id,
            data=data,
            is_extended_id=False,
            is_remote_frame=False,
            dlc=len(data)
        )
        try:
            self.bus.send(msg)
            self._log(f"CAN发送: ID=0x{can_id:03X}, Data={data.hex()}")
            return True
        except Exception as e:
            self._log(f"CAN发送失败: {str(e)}")
            return False

    def _recv_can_message(self, timeout=1.0):
        try:
            msg = self.bus.recv(timeout=timeout)
            if msg:
                self._log(f"CAN接收: ID=0x{msg.arbitration_id:03X}, Data={msg.data.hex()}")
                return msg.arbitration_id, msg.data
            return None, None
        except Exception as e:
            self._log(f"CAN接收失败: {str(e)}")
            return None, None

    def send_ota_trigger(self):
        trigger_cmd = bytes([0xBE, 0xAD, 0xBE, 0xEF, 0x01])
        self._log(f"发送OTA触发命令: ID=0x{CAN_ID_CALL_OTA:03X}, Data={trigger_cmd.hex()}")
        
        for _ in range(3):
            self._send_can_message(CAN_ID_CALL_OTA, trigger_cmd)
            time.sleep(0.1)
            
            start_time = time.time()
            while time.time() - start_time < 2:
                can_id, data = self._recv_can_message(timeout=0.5)
                if can_id == CAN_ID_CALL_OTA_ACK:
                    self._log(f"收到OTA确认: ID=0x{can_id:03X}, Data={data.hex()}")
                    return True
        
        self._log("未收到OTA确认")
        return False

    def send_data(self, data):
        total_size = len(data)
        self._log(f"准备发送数据: {total_size} 字节")

        if total_size <= 7:
            return self._send_single_frame(data)
        else:
            return self._send_multi_frame(data)

    def _send_single_frame(self, data):
        frame = bytearray(8)
        frame[0] = ISOTP_PCI_SINGLE | (len(data) & 0x0F)
        frame[1:1+len(data)] = data
        
        self._send_can_message(CAN_ID_OTA_SEND, frame)
        self._update_progress(100)
        return True

    def _send_multi_frame(self, data):
        total_size = len(data)
        
        first_frame = bytearray(8)
        first_frame[0] = ISOTP_PCI_FIRST | ((total_size >> 8) & 0x0F)
        first_frame[1] = total_size & 0xFF
        first_frame[2:8] = data[:6]
        
        self._log(f"发送首帧: {total_size} 字节")
        self._send_can_message(CAN_ID_OTA_SEND, first_frame)

        bs_count = DEFAULT_BLOCK_SIZE
        sn = 1
        offset = 6

        while offset < total_size:
            start_time = time.time()
            flow_control_received = False
            
            while time.time() - start_time < 5:
                can_id, msg_data = self._recv_can_message(timeout=0.5)
                if can_id == CAN_ID_OTA_SEND and len(msg_data) >= 3:
                    pci_type = msg_data[0] >> 4
                    if pci_type == ISOTP_PCI_FLOW_CONTROL >> 4:
                        fs = msg_data[0] & 0x0F
                        bs = msg_data[1]
                        st_min = msg_data[2]
                        
                        self._log(f"收到流控: FS={fs}, BS={bs}, STmin={st_min}")
                        
                        if fs == PCI_FLOW_OVERFLOW:
                            self._log("流控错误: 缓冲区溢出")
                            return False
                        elif fs == PCI_FLOW_WAIT:
                            time.sleep(0.1)
                            continue
                        
                        bs_count = bs if bs > 0 else DEFAULT_BLOCK_SIZE
                        flow_control_received = True
                        break
            
            if not flow_control_received:
                self._log("未收到流控帧")
                return False

            while bs_count > 0 and offset < total_size:
                remaining = total_size - offset
                data_len = min(7, remaining)
                
                cf_frame = bytearray(8)
                cf_frame[0] = ISOTP_PCI_CONSECUTIVE | (sn & 0x0F)
                cf_frame[1:1+data_len] = data[offset:offset+data_len]
                
                self._send_can_message(CAN_ID_OTA_SEND, cf_frame)
                
                offset += data_len
                sn = (sn + 1) % 16
                bs_count -= 1
                
                progress = min(95, int((offset / total_size) * 100))
                self._update_progress(progress)

                if st_min > 0:
                    time.sleep(st_min / 1000.0)

        self._log("多帧发送完成")
        return True

    def send_file(self, file_path):
        with open(file_path, 'rb') as f:
            file_data = f.read()
        
        file_size = len(file_data)
        file_name = file_path.split('/')[-1].split('\\')[-1]
        self._log(f"文件: {file_name}, 大小: {file_size} 字节")

        if not self.send_ota_trigger():
            return False

        time.sleep(0.5)

        if not self.send_data(file_data):
            return False

        end_cmd = bytes([0xBE, 0xAD, 0xBE, 0xEF, 0x02])
        self._log(f"发送OTA结束命令: ID=0x{CAN_ID_CALL_OTA:03X}, Data={end_cmd.hex()}")
        
        for _ in range(3):
            self._send_can_message(CAN_ID_CALL_OTA, end_cmd)
            time.sleep(0.5)
            
            can_id, data = self._recv_can_message(timeout=1)
            if can_id == CAN_ID_CALL_OTA_ACK:
                self._log(f"收到OTA结束确认")
                break

        self._update_progress(100)
        self._log("ISO-TP传输完成!")
        return True

    def abort(self):
        abort_frame = bytearray([0xBE, 0xAD, 0xBE, 0xEF, 0x00])
        self._send_can_message(CAN_ID_CALL_OTA, abort_frame)
        self._log("发送中止命令")