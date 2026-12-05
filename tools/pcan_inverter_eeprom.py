#!/usr/bin/env python3
"""Read and display every CM200DZ inverter EEPROM parameter over CAN.

Run: python tools/pcan_inverter_eeprom.py
Uses the trev-cantools adapter driver (PCAN, CANable or SocketCAN).
Read-only: this tool only sends 0x0C1 read requests (byte 2 = 0).
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path
import queue
import sys
import threading
import time
import tkinter as tk
from tkinter import ttk

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "flashing" / "trev-cantools"))
from drivers.adapter import ADAPTER_CHOICES, open_bus  # noqa: E402

import can  # noqa: E402

PARAM_REQUEST_ID = 0x0C1
PARAM_RESPONSE_ID = 0x0C2
CAN_ACTIVE_MSGS = 0x094


@dataclass(frozen=True)
class Param:
    section: str
    name: str
    address: int
    lo: int
    hi: int
    scale: float = 1.0  # displayed value = raw * scale
    unit: str = ""

    @property
    def signed(self) -> bool:
        return self.lo < 0


def _p(section, name, address, lo, hi, scale=1.0, unit=""):
    return Param(section, name, address, lo, hi, scale, unit)


# Mirrors CM200DZ_EepromTable in Core/Src/drivers/cm200dz.c (manual appendix A).
PARAMS = (
    _p("A.1 Motor configuration", "Motor type", 0x096, 0, 255),
    _p("A.1 Motor configuration", "Resolver PWM delay", 0x097, 0, 6250),
    _p("A.1 Motor configuration", "Gamma adjust", 0x098, -3599, 3599, 0.1, "deg"),
    _p("A.1 Motor configuration", "Sin offset", 0x09C, 0, 4096, 1, "ADC"),
    _p("A.1 Motor configuration", "Cos offset", 0x09D, 0, 4096, 1, "ADC"),
    _p("A.1 Motor configuration", "DC link FW reg use", 0x11E, 0, 1),
    _p("A.1 Motor configuration", "Self sense assist enabled", 0x0FB, 0, 1),

    _p("A.2 System configuration", "Serial number", 0x0AE, 0, 65535),
    _p("A.2 System configuration", "Precharge bypassed", 0x08C, 0, 1),
    _p("A.2 System configuration", "Run mode (0 torque, 1 speed)", 0x08E, 0, 1),
    _p("A.2 System configuration", "Inverter cmd mode (0 CAN, 1 VSM)", 0x08F, 0, 1),
    _p("A.2 System configuration", "Key switch mode", 0x095, 0, 1),
    _p("A.2 System configuration", "Discharge enable", 0x0AD, 0, 2),
    _p("A.2 System configuration", "Relay output state", 0x0AA, 0, 65535),

    _p("A.3 Continuous variable PWM", "PWM nominal freq", 0x0F1, 6, 24, 1, "kHz"),
    _p("A.3 Continuous variable PWM", "PWM min var freq", 0x0F6, 6, 24, 1, "kHz"),
    _p("A.3 Continuous variable PWM", "PWM max var freq", 0x0F7, 6, 24, 1, "kHz"),
    _p("A.3 Continuous variable PWM", "PWM stall freq", 0x0F5, 2, 24, 1, "kHz"),
    _p("A.3 Continuous variable PWM", "PWM var freq mode", 0x0FA, 0, 2),
    _p("A.3 Continuous variable PWM", "PWM var dwell rate", 0x0F8, 1, 65535, 3, "ms"),

    _p("A.4 CAN configuration", "CAN ID offset", 0x08D, 0, 0x7C0),
    _p("A.4 CAN configuration", "CAN extended msg ID", 0x090, 0, 1),
    _p("A.4 CAN configuration", "CAN J1939 option active", 0x0AB, 0, 1),
    _p("A.4 CAN configuration", "CAN OBD2 enable", 0x0B1, 0, 7),
    _p("A.4 CAN configuration", "CAN BMS limit enable", 0x0B2, 0, 1),
    _p("A.4 CAN configuration", "CAN command message active", 0x092, 0, 1),
    _p("A.4 CAN configuration", "CAN bit rate", 0x093, 125, 1000, 1, "kbps"),
    _p("A.4 CAN configuration", "CAN active msgs (32-bit)", CAN_ACTIVE_MSGS, 0, 65535),
    _p("A.4 CAN configuration", "CAN fast msg rate", 0x0EB, 0, 65535, 1, "ms"),
    _p("A.4 CAN configuration", "CAN slow msg rate", 0x0EC, 0, 65535, 1, "ms"),
    _p("A.4 CAN configuration", "CAN diag data TX active", 0x09E, 0, 1),
    _p("A.4 CAN configuration", "CAN inv enable switch active", 0x09F, 0, 1),
    _p("A.4 CAN configuration", "CAN timeout", 0x0AC, 0, 65535, 3, "ms"),
    _p("A.4 CAN configuration", "CAN slave cmd ID", 0x0E9, 0, 0x7FD),
    _p("A.4 CAN configuration", "CAN slave direction", 0x0EA, 0, 1),
    _p("A.4 CAN configuration", "CAN debounce counter max", 0x0EE, 0, 65535),
    _p("A.4 CAN configuration", "CAN debounce up count", 0x0EF, 0, 65535),
    _p("A.4 CAN configuration", "CAN debounce down count", 0x0F0, 0, 65535),

    _p("A.5 Current", "Iq limit", 0x064, 0, 65535, 0.1, "A"),
    _p("A.5 Current", "Id limit", 0x065, 0, 65535, 0.1, "A"),

    _p("A.6 Voltage and flux", "DC voltage limit", 0x066, 0, 10000, 0.1, "V"),
    _p("A.6 Voltage and flux", "DC voltage hysteresis", 0x067, 0, 300, 0.1, "V"),
    _p("A.6 Voltage and flux", "DC undervoltage threshold", 0x068, 0, 10000, 0.1, "V"),
    _p("A.6 Voltage and flux", "Vehicle flux", 0x06A, 0, 30000, 0.001, "Wb"),

    _p("A.7 Temperature", "Inverter overtemp limit", 0x070, -400, 1250, 0.1, "°C"),
    _p("A.7 Temperature", "Motor overtemp limit", 0x071, -400, 2500, 0.1, "°C"),
    _p("A.7 Temperature", "RTD selection", 0x0CB, 0, 3),

    _p("A.8 Accelerator and torque", "Accel pedal flipped", 0x084, 0, 1),
    _p("A.8 Accelerator and torque", "Pedal low", 0x078, 1, 500, 0.01, "V"),
    _p("A.8 Accelerator and torque", "Accel min", 0x079, 1, 500, 0.01, "V"),
    _p("A.8 Accelerator and torque", "Coast low", 0x07A, 1, 500, 0.01, "V"),
    _p("A.8 Accelerator and torque", "Coast high", 0x07B, 1, 500, 0.01, "V"),
    _p("A.8 Accelerator and torque", "Accel max", 0x07C, 1, 500, 0.01, "V"),
    _p("A.8 Accelerator and torque", "Pedal high", 0x07D, 1, 500, 0.01, "V"),
    _p("A.8 Accelerator and torque", "Motor torque limit", 0x081, 0, 32767, 0.1, "Nm"),
    _p("A.8 Accelerator and torque", "Regen torque limit", 0x082, 0, 32767, 0.1, "Nm"),
    _p("A.8 Accelerator and torque", "Torque rate limit", 0x0A8, 1, 2500, 0.1, "Nm"),
    _p("A.8 Accelerator and torque", "Full torque temp", 0x073, -400, 2500, 0.1, "°C"),
    _p("A.8 Accelerator and torque", "Zero torque temp", 0x072, -400, 2500, 0.1, "°C"),

    _p("A.9 Speed", "Motor overspeed", 0x06F, 1, 30000, 1, "rpm"),
    _p("A.9 Speed", "Max speed", 0x080, 1, 30000, 1, "rpm"),
    _p("A.9 Speed", "Regen fade speed", 0x07E, 0, 30000, 1, "rpm"),
    _p("A.9 Speed", "Break speed", 0x07F, 1, 30000, 1, "rpm"),
    _p("A.9 Speed", "Speed rate limit", 0x0A9, 100, 5100, 1, "rpm/s"),

    _p("A.10 PID regulators", "Kp torque", 0x0A4, 0, 65535, 0.0001),
    _p("A.10 PID regulators", "Ki torque", 0x0A5, 0, 65535, 0.0001),
    _p("A.10 PID regulators", "Kd torque", 0x0A6, 0, 65535, 0.01),
    _p("A.10 PID regulators", "Klp torque", 0x0A7, 0, 65535, 0.0001),
    _p("A.10 PID regulators", "Kp speed", 0x0A0, 0, 65535, 0.01),
    _p("A.10 PID regulators", "Ki speed", 0x0A1, 0, 65535, 0.0001),
    _p("A.10 PID regulators", "Kd speed", 0x0A2, 0, 65535, 0.01),
    _p("A.10 PID regulators", "Klp speed", 0x0A3, 0, 65535, 0.0001),

    _p("A.11 Shudder compensation", "Shudder comp enable", 0x0BB, 0, 2),
    _p("A.11 Shudder compensation", "Kp shudder", 0x0BC, 10, 5000, 0.01),
    _p("A.11 Shudder compensation", "Tclamp shudder", 0x0BD, 0, 1000, 0.1, "Nm"),
    _p("A.11 Shudder compensation", "Shudder filter freq", 0x0BE, 1, 200, 0.1, "Hz"),
    _p("A.11 Shudder compensation", "Shudder speed low", 0x0C0, 0, 32000, 1, "rpm"),
    _p("A.11 Shudder compensation", "Shudder speed high", 0x0C1, 0, 32000, 1, "rpm"),
    _p("A.11 Shudder compensation", "Shudder speed fade", 0x0BF, 0, 32000, 1, "rpm"),

    _p("A.12 Brake (VSM mode)", "Brake mode", 0x0B4, 0, 2),
    _p("A.12 Brake (VSM mode)", "Brake switch bypassed", 0x0C7, 0, 2),
    _p("A.12 Brake (VSM mode)", "Brake pedal flipped", 0x0BA, 0, 1),
    _p("A.12 Brake (VSM mode)", "Brake low", 0x0B5, 1, 500, 0.01, "V"),
    _p("A.12 Brake (VSM mode)", "Brake min", 0x0B6, 1, 500, 0.01, "V"),
    _p("A.12 Brake (VSM mode)", "Brake max", 0x0B7, 1, 500, 0.01, "V"),
    _p("A.12 Brake (VSM mode)", "Brake high", 0x0B8, 1, 500, 0.01, "V"),
    _p("A.12 Brake (VSM mode)", "Brake threshold low", 0x100, 1, 500, 0.01, "V"),
    _p("A.12 Brake (VSM mode)", "Brake threshold high", 0x101, 1, 500, 0.01, "V"),
    _p("A.12 Brake (VSM mode)", "Regen ramp rate", 0x0B9, 3, 20000, 0.001, "s"),

    _p("A.13 Active short circuit", "ASC enabled", 0x11B, 0, 3),
    _p("A.13 Active short circuit", "ASC delay", 0x11C, 0, 65535, 1, "us"),
    _p("A.13 Active short circuit", "ASC user off", 0x11D, 0, 65535),
)


class NotRecognized(Exception):
    pass


def _decimals(scale: float) -> int:
    text = f"{scale:.6f}".rstrip("0")
    return len(text.split(".")[1]) if "." in text else 0


def format_value(param: Param, raw: int) -> str:
    text = f"{raw * param.scale:.{_decimals(param.scale)}f}"
    return f"{text} {param.unit}".strip()


def decode(param: Param, data: bytes) -> tuple[int, str]:
    """Return (raw, display) for a 0x0C2 response payload."""
    lo = int.from_bytes(data[4:6], "little", signed=param.signed)
    if param.address == CAN_ACTIVE_MSGS:
        hi = int.from_bytes(data[6:8], "little")
        return lo, f"0x{hi:04X}{lo & 0xFFFF:04X}"
    return lo, format_value(param, lo)


def read_param(bus, address: int, timeout: float = 0.5) -> bytes:
    """Send one 0x0C1 read and return the matching 0x0C2 payload."""
    while bus.recv(timeout=0) is not None:  # drop stale responses
        pass
    request = bytearray(8)
    request[0:2] = address.to_bytes(2, "little")  # byte 2 = 0: read
    bus.send(can.Message(arbitration_id=PARAM_REQUEST_ID, is_extended_id=False,
                         data=bytes(request)), timeout=1.0)
    deadline = time.monotonic() + timeout
    while (remaining := deadline - time.monotonic()) > 0:
        msg = bus.recv(timeout=remaining)
        if (msg is None or msg.is_rx is False or msg.is_extended_id
                or msg.arbitration_id != PARAM_RESPONSE_ID or msg.is_error_frame
                or msg.is_remote_frame or len(msg.data) != 8):
            continue
        reply_address = int.from_bytes(msg.data[0:2], "little")
        if reply_address == address:
            return bytes(msg.data)
        if reply_address == 0:
            raise NotRecognized("Address not recognized by inverter")
    raise TimeoutError("No response")


class InverterEepromGui:
    def __init__(self, root: tk.Tk, args: argparse.Namespace):
        self.root = root
        self.bus_context = None
        self.bus = None
        self.busy = False
        self.closing = False
        self.cancel = threading.Event()
        self.events: queue.Queue = queue.Queue()
        self.items: dict[int, str] = {}

        root.title("CM200DZ EEPROM parameters")
        root.geometry("900x700")
        panel = ttk.Frame(root, padding=12)
        panel.pack(fill="both", expand=True)

        bar = ttk.Frame(panel)
        bar.pack(fill="x")
        self.adapter = tk.StringVar(value=args.adapter)
        self.channel = tk.StringVar(value=args.channel or "")
        self.bitrate = tk.StringVar(value=str(args.bitrate))
        ttk.Label(bar, text="Adapter").pack(side="left", padx=(0, 4))
        self.adapter_box = ttk.Combobox(bar, textvariable=self.adapter, values=ADAPTER_CHOICES,
                                        width=10, state="readonly")
        self.adapter_box.pack(side="left", padx=(0, 10))
        ttk.Label(bar, text="Channel").pack(side="left", padx=(0, 4))
        self.channel_entry = ttk.Entry(bar, textvariable=self.channel, width=14)
        self.channel_entry.pack(side="left", padx=(0, 10))
        ttk.Label(bar, text="Bitrate").pack(side="left", padx=(0, 4))
        self.bitrate_entry = ttk.Entry(bar, textvariable=self.bitrate, width=9)
        self.bitrate_entry.pack(side="left", padx=(0, 10))
        self.connect_button = ttk.Button(bar, text="Connect", command=self.toggle_connection)
        self.connect_button.pack(side="left", padx=(0, 6))
        self.read_button = ttk.Button(bar, text="Read all", command=self.read_all)
        self.read_button.pack(side="left", padx=(0, 6))
        self.stop_button = ttk.Button(bar, text="Stop", command=self.cancel.set)
        self.stop_button.pack(side="left")

        tree_frame = ttk.Frame(panel)
        tree_frame.pack(fill="both", expand=True, pady=10)
        columns = ("address", "value", "raw", "range", "status")
        self.tree = ttk.Treeview(tree_frame, columns=columns, selectmode="browse")
        for column, label, width, anchor in (("#0", "Parameter", 280, "w"),
                                             ("address", "Address", 70, "center"),
                                             ("value", "Value", 130, "e"),
                                             ("raw", "Raw", 70, "e"),
                                             ("range", "Range (raw)", 110, "center"),
                                             ("status", "Status", 200, "w")):
            self.tree.heading(column, text=label, anchor=anchor)
            self.tree.column(column, width=width, anchor=anchor, stretch=column in ("#0", "status"))
        scroll = ttk.Scrollbar(tree_frame, orient="vertical", command=self.tree.yview)
        self.tree.configure(yscrollcommand=scroll.set)
        self.tree.pack(side="left", fill="both", expand=True)
        scroll.pack(side="right", fill="y")
        self.tree.tag_configure("bad", foreground="#B00020")
        self.tree.tag_configure("section", font=("TkDefaultFont", 9, "bold"))

        sections: dict[str, str] = {}
        for param in PARAMS:
            if param.section not in sections:
                sections[param.section] = self.tree.insert("", "end", text=param.section,
                                                           open=True, tags=("section",))
            self.items[param.address] = self.tree.insert(
                sections[param.section], "end", text=param.name,
                values=(f"0x{param.address:03X}", "", "", f"{param.lo}..{param.hi}", "Not read"))

        self.status = tk.StringVar(value="Disconnected.")
        ttk.Label(panel, textvariable=self.status).pack(anchor="w")
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.update_controls()
        root.after(50, self.poll)

    def update_controls(self):
        connected = self.bus is not None
        for widget in (self.channel_entry, self.bitrate_entry):
            widget.state(["disabled"] if connected or self.busy else ["!disabled"])
        self.adapter_box.state(["disabled"] if connected or self.busy else ["readonly"])
        self.connect_button.configure(text="Disconnect" if connected else "Connect")
        self.connect_button.state(["disabled"] if self.busy else ["!disabled"])
        self.read_button.state(["!disabled"] if connected and not self.busy else ["disabled"])
        self.stop_button.state(["!disabled"] if self.busy else ["disabled"])

    def start(self, work):
        if self.busy:
            return
        self.busy = True
        self.cancel.clear()
        self.update_controls()

        def run():
            try:
                work()
            except Exception as exc:
                self.events.put(("status", f"Error: {exc}"))
            finally:
                self.events.put(("done", None))

        threading.Thread(target=run, daemon=True).start()

    def toggle_connection(self):
        if self.bus is not None:
            self.disconnect()
            self.status.set("Disconnected.")
            self.update_controls()
            return
        try:
            bitrate = int(self.bitrate.get())
        except ValueError:
            self.status.set("Bitrate must be a whole number.")
            return
        adapter, channel = self.adapter.get(), self.channel.get().strip() or None
        self.status.set("Opening adapter...")

        def connect():
            context = open_bus(adapter, channel, bitrate)
            bus = context.__enter__()
            self.events.put(("connected", (context, bus)))

        self.start(connect)

    def disconnect(self):
        if self.bus_context is not None:
            try:
                self.bus_context.__exit__(None, None, None)
            finally:
                self.bus_context = self.bus = None

    def read_all(self):
        if self.bus is None or self.busy:
            return
        for address, item in self.items.items():
            self.tree.set(item, "value", "")
            self.tree.set(item, "raw", "")
            self.tree.set(item, "status", "Waiting...")
            self.tree.item(item, tags=())
        bus = self.bus

        def work():
            ok = 0
            for index, param in enumerate(PARAMS, 1):
                if self.cancel.is_set():
                    self.events.put(("status", f"Stopped after {index - 1}/{len(PARAMS)}."))
                    return
                self.events.put(("status", f"Reading {index}/{len(PARAMS)}: {param.name}"))
                error = None
                for _ in range(2):  # one retry on timeout
                    try:
                        data = read_param(bus, param.address)
                        break
                    except TimeoutError as exc:
                        error = str(exc)
                    except NotRecognized as exc:
                        error = str(exc)
                        break
                else:
                    data = None
                if error and data is None:
                    self.events.put(("row_error", (param, error)))
                    continue
                ok += 1
                self.events.put(("row", (param, data)))
            self.events.put(("status", f"Read complete: {ok}/{len(PARAMS)} parameters."))

        self.start(work)

    def poll(self):
        while True:
            try:
                kind, payload = self.events.get_nowait()
            except queue.Empty:
                break
            if kind == "done":
                self.busy = False
                self.update_controls()
            elif kind == "connected":
                self.bus_context, self.bus = payload
                self.status.set("Connected. Click Read all.")
                self.update_controls()
            elif kind == "status":
                self.status.set(payload)
            elif kind == "row":
                param, data = payload
                raw, text = decode(param, data)
                item = self.items[param.address]
                in_range = param.lo <= raw <= param.hi
                self.tree.set(item, "value", text)
                self.tree.set(item, "raw", str(raw))
                self.tree.set(item, "status", "OK" if in_range else "Outside manual range")
                self.tree.item(item, tags=() if in_range else ("bad",))
            elif kind == "row_error":
                param, error = payload
                item = self.items[param.address]
                self.tree.set(item, "status", error)
                self.tree.item(item, tags=("bad",))
        if self.closing and not self.busy:
            self.disconnect()
            self.root.destroy()
            return
        self.root.after(50, self.poll)

    def close(self):
        self.closing = True
        self.cancel.set()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--adapter", choices=ADAPTER_CHOICES, default="auto")
    parser.add_argument("--channel", help="e.g. PCAN_USBBUS1, can0, or CANable index")
    parser.add_argument("--bitrate", type=int, default=500_000)
    args = parser.parse_args()
    root = tk.Tk()
    InverterEepromGui(root, args)
    root.mainloop()


if __name__ == "__main__":
    main()
