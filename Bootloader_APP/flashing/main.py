import tkinter as tk
from tkinter import ttk, filedialog, messagebox
import threading
import queue
import os
import serial.tools.list_ports


class OtaFlasherApp:
    def __init__(self, root):
        self.root = root
        self.root.title("STM32 IAP OTA 烧录工具")
        self.root.geometry("800x600")
        self.root.resizable(True, True)

        self.mode = tk.StringVar(value="uart")
        self.selected_file = tk.StringVar(value="")
        self.port_name = tk.StringVar(value="")
        self.baud_rate = tk.StringVar(value="115200")
        self.can_interface = tk.StringVar(value="socketcan")
        self.can_channel = tk.StringVar(value="can0")
        self.can_bitrate = tk.StringVar(value="250000")

        self.is_connecting = False
        self.is_flashing = False
        self.ymodem_sender = None
        self.isotp_sender = None
        self.log_queue = queue.Queue()

        self._setup_ui()
        self._start_log_processor()
        self._refresh_ports()

    def _setup_ui(self):
        notebook = ttk.Notebook(self.root)
        notebook.pack(fill=tk.BOTH, expand=True, padx=10, pady=10)

        uart_frame = ttk.Frame(notebook)
        can_frame = ttk.Frame(notebook)
        notebook.add(uart_frame, text="串口 ISO-TP(升级器)")
        notebook.add(can_frame, text="CAN ISO-TP")

        self._setup_uart_tab(uart_frame)
        self._setup_can_tab(can_frame)

        control_frame = ttk.Frame(self.root)
        control_frame.pack(fill=tk.X, padx=10, pady=5)

        self.file_label = ttk.Label(control_frame, text="固件文件:")
        self.file_label.pack(side=tk.LEFT, padx=5)

        self.file_entry = ttk.Entry(control_frame, textvariable=self.selected_file, state='readonly', width=60)
        self.file_entry.pack(side=tk.LEFT, padx=5)

        self.browse_btn = ttk.Button(control_frame, text="浏览", command=self._browse_file)
        self.browse_btn.pack(side=tk.LEFT, padx=5)

        action_frame = ttk.Frame(self.root)
        action_frame.pack(fill=tk.X, padx=10, pady=5)

        self.connect_btn = ttk.Button(action_frame, text="连接", command=self._connect)
        self.connect_btn.pack(side=tk.LEFT, padx=5)

        self.disconnect_btn = ttk.Button(action_frame, text="断开", command=self._disconnect, state=tk.DISABLED)
        self.disconnect_btn.pack(side=tk.LEFT, padx=5)

        self.start_btn = ttk.Button(action_frame, text="开始烧录", command=self._start_flash, state=tk.DISABLED)
        self.start_btn.pack(side=tk.LEFT, padx=5)

        self.abort_btn = ttk.Button(action_frame, text="中止", command=self._abort_flash, state=tk.DISABLED)
        self.abort_btn.pack(side=tk.LEFT, padx=5)

        progress_frame = ttk.Frame(self.root)
        progress_frame.pack(fill=tk.X, padx=10, pady=5)

        self.progress_bar = ttk.Progressbar(progress_frame, orient=tk.HORIZONTAL, length=100, mode='determinate')
        self.progress_bar.pack(fill=tk.X, padx=5)

        self.progress_label = ttk.Label(progress_frame, text="进度: 0%")
        self.progress_label.pack(side=tk.RIGHT, padx=5)

        log_frame = ttk.Frame(self.root)
        log_frame.pack(fill=tk.BOTH, expand=True, padx=10, pady=5)

        self.log_text = tk.Text(log_frame, wrap=tk.WORD, font=('Consolas', 10))
        self.log_text.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)

        scrollbar = ttk.Scrollbar(log_frame, orient=tk.VERTICAL, command=self.log_text.yview)
        scrollbar.pack(side=tk.RIGHT, fill=tk.Y)
        self.log_text.configure(yscrollcommand=scrollbar.set)

        self.log_text.tag_configure('error', foreground='red')
        self.log_text.tag_configure('success', foreground='green')
        self.log_text.tag_configure('info', foreground='blue')

    def _setup_uart_tab(self, parent):
        port_frame = ttk.LabelFrame(parent, text="串口设置")
        port_frame.pack(fill=tk.X, padx=10, pady=10)

        ttk.Label(port_frame, text="串口:").grid(row=0, column=0, padx=5, pady=5, sticky=tk.W)
        self.port_combo = ttk.Combobox(port_frame, textvariable=self.port_name, width=20, state='readonly')
        self.port_combo.grid(row=0, column=1, padx=5, pady=5)
        self.port_combo.bind('<<ComboboxSelected>>', self._on_port_selected)

        ttk.Button(port_frame, text="刷新", command=self._refresh_ports).grid(row=0, column=2, padx=5, pady=5)

        ttk.Label(port_frame, text="波特率:").grid(row=1, column=0, padx=5, pady=5, sticky=tk.W)
        self.baud_combo = ttk.Combobox(port_frame, textvariable=self.baud_rate, 
                                       values=['9600', '19200', '38400', '57600', '115200', '230400', '460800', '921600'],
                                       width=20, state='readonly')
        self.baud_combo.grid(row=1, column=1, padx=5, pady=5)

    def _setup_can_tab(self, parent):
        can_frame = ttk.LabelFrame(parent, text="CAN设置")
        can_frame.pack(fill=tk.X, padx=10, pady=10)

        ttk.Label(can_frame, text="接口:").grid(row=0, column=0, padx=5, pady=5, sticky=tk.W)
        self.iface_combo = ttk.Combobox(can_frame, textvariable=self.can_interface,
                                        values=['socketcan', 'pcan', 'kvaser', 'usb2can', 'virtual'],
                                        width=15, state='readonly')
        self.iface_combo.grid(row=0, column=1, padx=5, pady=5)

        ttk.Label(can_frame, text="通道:").grid(row=1, column=0, padx=5, pady=5, sticky=tk.W)
        self.channel_combo = ttk.Combobox(can_frame, textvariable=self.can_channel,
                                          values=['can0', 'can1', 'PCAN_USBBUS1', 'virtual'],
                                          width=15, state='readonly')
        self.channel_combo.grid(row=1, column=1, padx=5, pady=5)

        ttk.Label(can_frame, text="波特率:").grid(row=2, column=0, padx=5, pady=5, sticky=tk.W)
        self.bitrate_combo = ttk.Combobox(can_frame, textvariable=self.can_bitrate,
                                          values=['125000', '250000', '500000', '1000000'],
                                          width=15, state='readonly')
        self.bitrate_combo.grid(row=2, column=1, padx=5, pady=5)

    def _refresh_ports(self):
        ports = []
        port_descriptions = []
        try:
            for port in serial.tools.list_ports.comports():
                desc = port.description if port.description else "未知设备"
                display = f"{port.device} - {desc}"
                ports.append(display)
                port_descriptions.append((port.device, desc))
        except Exception as e:
            self._log(f"获取串口列表失败: {e}", 'error')
        
        self.port_combo['values'] = ports
        self._port_mapping = port_descriptions
        if ports:
            self.port_name.set(ports[0])
            self._log(f"检测到 {len(ports)} 个串口: {', '.join(ports)}")

    def _on_port_selected(self, event):
        pass

    def _browse_file(self):
        file_path = filedialog.askopenfilename(
            title="选择固件文件",
            filetypes=[("Bin文件", "*.bin"), ("Hex文件", "*.hex"), ("所有文件", "*.*")]
        )
        if file_path:
            self.selected_file.set(file_path)
            self._log(f"选择文件: {file_path}", 'info')
            if self.is_connecting:
                self.start_btn.config(state=tk.NORMAL)

    def _log(self, msg, tag='info'):
        self.log_queue.put((msg, tag))

    def _start_log_processor(self):
        def process_log():
            while True:
                try:
                    msg, tag = self.log_queue.get(timeout=0.1)
                    timestamp = "[{}] ".format(self._get_timestamp())
                    self.log_text.insert(tk.END, timestamp + msg + "\n", tag)
                    self.log_text.see(tk.END)
                except queue.Empty:
                    pass
        
        self.log_thread = threading.Thread(target=process_log, daemon=True)
        self.log_thread.start()

    def _get_timestamp(self):
        import time
        return time.strftime("%H:%M:%S")

    def _update_progress(self, progress):
        self.root.after(0, self._do_update_progress, progress)

    def _do_update_progress(self, progress):
        self.progress_bar['value'] = progress
        self.progress_label['text'] = f"进度: {progress}%"

    def _connect(self):
        if self.is_connecting:
            return

        tab_idx = self.root.winfo_children()[0].index(self.root.winfo_children()[0].select())
        
        try:
            if tab_idx == 0:
                from ymodem_sender import YmodemSender
                selected = self.port_name.get()
                actual_port = selected.split(' - ')[0] if ' - ' in selected else selected
                self._log(f"[DIAG] 选择的串口: {selected} -> 实际打开: {actual_port}")
                self.ymodem_sender = YmodemSender(
                    serial_port=actual_port,
                    baud_rate=int(self.baud_rate.get())
                )
                self.ymodem_sender.set_log_callback(self._log)
                self.ymodem_sender.set_progress_callback(self._update_progress)
                self.ymodem_sender.connect()
            else:
                from isotp_sender import IsoTpSender
                self.isotp_sender = IsoTpSender(
                    interface=self.can_interface.get(),
                    channel=self.can_channel.get(),
                    bitrate=int(self.can_bitrate.get())
                )
                self.isotp_sender.set_log_callback(self._log)
                self.isotp_sender.set_progress_callback(self._update_progress)
                if not self.isotp_sender.connect():
                    raise Exception("CAN连接失败")

            self.is_connecting = True
            self.connect_btn.config(state=tk.DISABLED)
            self.disconnect_btn.config(state=tk.NORMAL)
            if self.selected_file.get():
                self.start_btn.config(state=tk.NORMAL)
            self._log("连接成功", 'success')

        except Exception as e:
            self._log(f"连接失败: {e}", 'error')
            messagebox.showerror("连接失败", str(e))

    def _disconnect(self):
        if not self.is_connecting:
            return

        try:
            if self.ymodem_sender:
                self.ymodem_sender.disconnect()
                self.ymodem_sender = None
            if self.isotp_sender:
                self.isotp_sender.disconnect()
                self.isotp_sender = None

            self.is_connecting = False
            self.connect_btn.config(state=tk.NORMAL)
            self.disconnect_btn.config(state=tk.DISABLED)
            self.start_btn.config(state=tk.DISABLED)
            self.abort_btn.config(state=tk.DISABLED)
            self._log("已断开连接", 'info')

        except Exception as e:
            self._log(f"断开失败: {e}", 'error')

    def _start_flash(self):
        if self.is_flashing or not self.is_connecting:
            return

        file_path = self.selected_file.get()
        if not file_path or not os.path.exists(file_path):
            messagebox.showwarning("警告", "请选择有效的固件文件")
            return

        tab_idx = self.root.winfo_children()[0].index(self.root.winfo_children()[0].select())
        
        # ⚠️ 阶段4改动: 弹窗提示改为"先复位, 后烧录"
        # 旧提示"先点确定,再复位"会诱导用户抢时序, 错过就要重来
        # 新提示配合升级器 0x0B3 周期性重发 (200ms/次, 5s 内),
        # 允许用户在主控 Bootloader 30 秒窗口内任意时间点击烧录
        flash_tip = (
            "操作步骤：\n\n"
            "1. 先按一下设备的复位键（让主控从 APP 进入 Bootloader）\n"
            "2. 再点击[确定]按钮开始烧录\n\n"
            "主控在 Bootloader 中有 30 秒窗口接收 OTA 触发命令，\n"
            "可以在窗口内任意时间点击，不必抢时序！\n\n"
            "如果主控一直未在 Bootloader 中，等待 5 秒后会超时失败。")

        if tab_idx == 0:
            result = messagebox.askokcancel("准备烧录", flash_tip)
            if not result:
                return
        else:
            result = messagebox.askokcancel("准备烧录", flash_tip)
            if not result:
                return

        self.is_flashing = True
        self.start_btn.config(state=tk.DISABLED)
        self.abort_btn.config(state=tk.NORMAL)
        self.connect_btn.config(state=tk.DISABLED)
        self.disconnect_btn.config(state=tk.DISABLED)
        self.progress_bar['value'] = 0
        self.progress_label['text'] = "进度: 0%"

        def flash_thread():
            try:
                success = False
                if tab_idx == 0:
                    if self.ymodem_sender:
                        success = self.ymodem_sender.send_file(file_path)
                else:
                    if self.isotp_sender:
                        success = self.isotp_sender.send_file(file_path)

                if success:
                    self._update_progress(100)
                    self._log("烧录成功!", 'success')
                    messagebox.showinfo("成功", "固件烧录成功!")
                else:
                    self._log("烧录失败", 'error')
                    messagebox.showerror("失败", "固件烧录失败!")

            except Exception as e:
                self._log(f"烧录异常: {e}", 'error')
                messagebox.showerror("异常", str(e))
            finally:
                self.is_flashing = False
                self.root.after(0, self._on_flash_done)

        self.flash_thread = threading.Thread(target=flash_thread, daemon=True)
        self.flash_thread.start()

    def _abort_flash(self):
        if not self.is_flashing:
            return

        try:
            if self.ymodem_sender:
                self.ymodem_sender.abort()
            if self.isotp_sender:
                self.isotp_sender.abort()
            
            self._log("用户中止烧录", 'info')
            
        except Exception as e:
            self._log(f"中止失败: {e}", 'error')

    def _on_flash_done(self):
        self.start_btn.config(state=tk.NORMAL if self.is_connecting and self.selected_file.get() else tk.DISABLED)
        self.abort_btn.config(state=tk.DISABLED)
        self.disconnect_btn.config(state=tk.NORMAL if self.is_connecting else tk.DISABLED)
        self.connect_btn.config(state=tk.NORMAL if not self.is_connecting else tk.DISABLED)


if __name__ == "__main__":
    root = tk.Tk()
    app = OtaFlasherApp(root)
    root.mainloop()