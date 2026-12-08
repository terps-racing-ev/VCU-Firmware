#!/usr/bin/env python3
"""Generate a DBC for the VCU debug CAN protocol.

The message layout mirrors Core/Inc/managers/debug_manager.h and
Core/Src/managers/debug_manager.c. The firmware uses 29-bit extended CAN IDs:

    [23:16] command, [15:8] board ID, [7:0] subtype

No third-party Python packages are required.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
from pathlib import Path


CAN_DEBUG_CMD = 0xD0
CAN_DEBUG_REPLY = 0xD1
CAN_DEBUG_DATA = 0xD2


@dataclass(frozen=True)
class Signal:
    name: str
    start: int
    length: int
    signed: bool = False
    factor: float = 1
    offset: float = 0
    minimum: float = 0
    maximum: float = 0
    unit: str = ""
    comment: str = ""
    values: dict[int, str] = field(default_factory=dict)


@dataclass(frozen=True)
class Message:
    can_id: int
    name: str
    length: int
    transmitter: str
    receiver: str
    signals: tuple[Signal, ...]
    comment: str = ""


def unsigned_max(length: int) -> int:
    return (1 << length) - 1


def sig(
    name: str,
    start: int,
    length: int,
    *,
    signed: bool = False,
    unit: str = "",
    comment: str = "",
    values: dict[int, str] | None = None,
) -> Signal:
    if signed:
        minimum = -(1 << (length - 1))
        maximum = (1 << (length - 1)) - 1
    else:
        minimum = 0
        maximum = unsigned_max(length)
    return Signal(
        name=name,
        start=start,
        length=length,
        signed=signed,
        minimum=minimum,
        maximum=maximum,
        unit=unit,
        comment=comment,
        values=values or {},
    )


MODE_VALUES = {0: "Off", 1: "Snapshot", 2: "Periodic"}
RESULT_VALUES = {
    0: "OK",
    1: "BadLength",
    2: "BadMode",
    3: "BadGroupMask",
    4: "BadPeriod",
    5: "NotInitialized",
    6: "BadEnable",
    7: "BadDuty",
    8: "ApplyFailed",
}
EFUSE_STATUS_VALUES = {
    0: "Uninitialized",
    1: "Off",
    2: "On",
    3: "OpenLoad",
    4: "OverCurrent",
    5: "ShortCircuit",
    6: "DiagnosticError",
    7: "Stale",
}


def make_id(command: int, board_id: int, subtype: int = 0) -> int:
    return (command << 16) | (board_id << 8) | subtype


def sequence() -> Signal:
    return sig("SnapshotSequence", 0, 8)


def efuse_signals() -> tuple[Signal, ...]:
    return (
        sequence(),
        sig("Status", 8, 3, values=EFUSE_STATUS_VALUES),
        sig("Command", 11, 1, values={0: "Off", 1: "On"}),
        sig("OutputEnabled", 12, 1, values={0: "Disabled", 1: "Enabled"}),
        sig("DiagnosticEnabled", 13, 1, values={0: "Disabled", 1: "Enabled"}),
        sig("FaultLatched", 14, 1, values={0: "NoFault", 1: "Fault"}),
        sig("CurrentConfigValid", 15, 1, values={0: "Invalid", 1: "Valid"}),
        sig("CurrentRaw", 16, 16, comment="Raw ADC count."),
        sig("Current", 32, 32, signed=True, unit="mA"),
    )


def build_messages(board_id: int) -> list[Message]:
    data_id = lambda subtype: make_id(CAN_DEBUG_DATA, board_id, subtype)

    messages = [
        Message(
            make_id(CAN_DEBUG_CMD, board_id),
            "VCU_DebugCommand",
            5,
            "DebugTool",
            "VCU",
            (
                sig("Mode", 0, 8, values=MODE_VALUES),
                sig(
                    "GroupMask",
                    8,
                    8,
                    comment=(
                        "Bit mask: bit 0 digital, 1 analog, 2 converted, "
                        "3 eFuse, 4 PWM. Zero selects all groups."
                    ),
                ),
                sig("Period", 16, 16, unit="ms"),
                sig("Token", 32, 8, comment="Echoed in VCU_DebugReply."),
            ),
            "Configure or stop VCU debug telemetry.",
        ),
        Message(
            make_id(CAN_DEBUG_REPLY, board_id),
            "VCU_DebugReply",
            6,
            "VCU",
            "DebugTool",
            (
                sig("Token", 0, 8),
                sig("Result", 8, 8, values=RESULT_VALUES),
                sig("Mode", 16, 8, values=MODE_VALUES),
                sig("GroupMask", 24, 8),
                sig("Period", 32, 16, unit="ms"),
            ),
            "Acknowledgement for VCU_DebugCommand.",
        ),
        Message(
            make_id(CAN_DEBUG_CMD, board_id, 0x01),
            "VCU_DebugDRSPWMCommand",
            4,
            "DebugTool",
            "VCU",
            (
                sig("Enabled", 0, 8, values={0: "Disabled", 1: "Enabled"}),
                sig(
                    "Duty",
                    8,
                    16,
                    unit="permille",
                    comment="Valid range is 0..1000.",
                ),
                sig("Token", 24, 8, comment="Echoed in VCU_DebugDRSPWMReply."),
            ),
            (
                "Temporarily control DRS PWM for debugging. An enabled command "
                "expires after 10 seconds unless renewed."
            ),
        ),
        Message(
            make_id(CAN_DEBUG_REPLY, board_id, 0x01),
            "VCU_DebugDRSPWMReply",
            5,
            "VCU",
            "DebugTool",
            (
                sig("Token", 0, 8),
                sig("Result", 8, 8, values=RESULT_VALUES),
                sig("AppliedEnabled", 16, 8, values={0: "Disabled", 1: "Enabled"}),
                sig("AppliedDuty", 24, 16, unit="permille"),
            ),
            "Acknowledgement and applied state for VCU_DebugDRSPWMCommand.",
        ),
        Message(
            data_id(0x00),
            "VCU_DebugHeader",
            5,
            "VCU",
            "DebugTool",
            (
                sequence(),
                sig("Mode", 8, 8, values=MODE_VALUES),
                sig("GroupMask", 16, 8),
                sig("ProtocolVersion", 24, 8),
                sig("FrameCount", 32, 8),
            ),
            "First frame in each debug snapshot.",
        ),
        Message(
            data_id(0x01),
            "VCU_DebugDigitalIO",
            5,
            "VCU",
            "DebugTool",
            (
                sequence(),
                sig("RTD", 8, 1),
                sig("BSPDLatched", 9, 1),
                sig("BSPDFault", 10, 1),
                sig("IMDLatched", 11, 1),
                sig("BMSLatched", 12, 1),
                sig("SDCPostRaw", 13, 1),
                sig("SDCPostILS", 14, 1),
                sig("SDCPostButtons", 15, 1),
                sig("TSSIGreen", 24, 1),
                sig("TSSIRed", 25, 1),
                sig("BrakeLight", 26, 1),
                sig("Buzzer", 27, 1),
                sig("DataRailEnable", 28, 1),
                sig("DataRailDiagnosticEnable", 29, 1),
                sig("RTMLampCheck", 30, 1),
            ),
        ),
        Message(
            data_id(0x10),
            "VCU_DebugAnalog0",
            7,
            "VCU",
            "DebugTool",
            (
                sequence(),
                sig("APPS1Raw", 8, 16),
                sig("APPS2Raw", 24, 16),
                sig("FrontBrakePressureRaw", 40, 16),
            ),
        ),
        Message(
            data_id(0x11),
            "VCU_DebugAnalog1",
            7,
            "VCU",
            "DebugTool",
            (
                sequence(),
                sig("RearBrakePressureRaw", 8, 16),
                sig("Input12VRaw", 24, 16),
                sig("Output5VRaw", 40, 16),
            ),
        ),
        Message(
            data_id(0x12),
            "VCU_DebugAnalog2",
            7,
            "VCU",
            "DebugTool",
            (
                sequence(),
                sig("DataRailRaw", 8, 16),
                sig("LVCurrentRaw", 24, 16),
                sig("HVCurrentRaw", 40, 16),
            ),
        ),
        Message(
            data_id(0x20),
            "VCU_DebugVoltages",
            7,
            "VCU",
            "DebugTool",
            (
                sequence(),
                sig("Input12V", 8, 24, unit="mV"),
                sig("Output5V", 32, 24, unit="mV"),
            ),
        ),
        Message(
            data_id(0x21),
            "VCU_DebugCurrents",
            7,
            "VCU",
            "DebugTool",
            (
                sequence(),
                sig("LVCurrent", 8, 24, signed=True, unit="mA"),
                sig("HVCurrent", 32, 24, signed=True, unit="mA"),
            ),
        ),
    ]

    for subtype, name in (
        (0x30, "BatteryFanLeft"),
        (0x31, "BatteryFanRight"),
        (0x32, "RadiatorFan"),
        (0x33, "Pump"),
        (0x34, "DRS"),
    ):
        messages.append(
            Message(
                data_id(subtype),
                f"VCU_DebugEFuse{name}",
                8,
                "VCU",
                "DebugTool",
                efuse_signals(),
            )
        )

    messages.append(
        Message(
            data_id(0x40),
            "VCU_DebugDRSPWM",
            3,
            "VCU",
            "DebugTool",
            (
                sequence(),
                sig("Duty", 8, 16, unit="permille"),
            ),
        )
    )
    return messages


def dbc_number(value: float) -> str:
    return str(int(value)) if float(value).is_integer() else str(value)


def dbc_extended_id(can_id: int) -> int:
    # DBC marks 29-bit identifiers by setting bit 31 of the stored ID.
    return can_id | 0x80000000


def escape_dbc(text: str) -> str:
    return text.replace("\\", "\\\\").replace('"', '\\"')


def render_dbc(board_id: int) -> str:
    messages = build_messages(board_id)
    lines = [
        'VERSION "VCU debug protocol 2"',
        "",
        "NS_ :",
        "    CM_",
        "    VAL_",
        "",
        "BS_:",
        "",
        "BU_: VCU DebugTool",
        "",
    ]

    for message in messages:
        stored_id = dbc_extended_id(message.can_id)
        lines.append(
            f"BO_ {stored_id} {message.name}: {message.length} {message.transmitter}"
        )
        for signal in message.signals:
            sign = "-" if signal.signed else "+"
            lines.append(
                f" SG_ {signal.name} : {signal.start}|{signal.length}@1{sign} "
                f"({dbc_number(signal.factor)},{dbc_number(signal.offset)}) "
                f"[{dbc_number(signal.minimum)}|{dbc_number(signal.maximum)}] "
                f'"{escape_dbc(signal.unit)}" {message.receiver}'
            )
        lines.append("")

    lines.append(
        f'CM_ "Generated for VCU board ID {board_id}; all message IDs are extended.";'
    )
    for message in messages:
        stored_id = dbc_extended_id(message.can_id)
        if message.comment:
            lines.append(
                f'CM_ BO_ {stored_id} "{escape_dbc(message.comment)}";'
            )
        for signal in message.signals:
            if signal.comment:
                lines.append(
                    f'CM_ SG_ {stored_id} {signal.name} '
                    f'"{escape_dbc(signal.comment)}";'
                )
            if signal.values:
                choices = " ".join(
                    f'{value} "{escape_dbc(label)}"'
                    for value, label in sorted(signal.values.items())
                )
                lines.append(f"VAL_ {stored_id} {signal.name} {choices} ;")

    lines.append("")
    return "\n".join(lines)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Generate a DBC for all VCU debug CAN messages."
    )
    parser.add_argument(
        "--board-id",
        type=lambda value: int(value, 0),
        default=0,
        help="VCU board ID in the range 0..255 (default: 0).",
    )
    parser.add_argument(
        "--output",
        type=Path,
        help="Output DBC path (default: tools/vcu_debug_board_<id>.dbc).",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if not 0 <= args.board_id <= 0xFF:
        raise SystemExit("--board-id must be between 0 and 255")

    output = args.output
    if output is None:
        output = Path(__file__).resolve().parent / f"vcu_debug_board_{args.board_id}.dbc"

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(render_dbc(args.board_id), encoding="utf-8", newline="\n")
    print(f"Wrote {output} for board ID {args.board_id}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
