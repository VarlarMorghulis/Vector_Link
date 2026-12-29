"""Generate the Qt and STM32 parameter catalog from the Vector Link workbook."""

from __future__ import annotations

import argparse
import json
import re
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET


NS = "http://schemas.openxmlformats.org/spreadsheetml/2006/main"

# Wire IDs and protocol spellings are stable even if a workbook row is renamed
# or removed. The workbook describes the UI; it must not delete firmware APIs.
FIRMWARE_PROTOCOL_IDS = {
    "MOTOR_CONTROL_MOTOR_POLE_PAIRS": 0x0100,
    "MOTOR_CONTROL_MOTOR_PHASE_RESISTANCE": 0x0101,
    "MOTOR_CONTROL_MOTOR_D_INDUCTANCE": 0x0102,
    "MOTOR_CONTROL_MOTOR_Q_INDUCTANCE": 0x0103,
    "MOTOR_CONTROL_MOTOR_FLUX": 0x0104,
    "ON_BOARD_ENCODER_ENABLE": 0x0105,
    "ON_BOARD_ENCODER_TYPE": 0x0106,
    "ON_BOARD_ENCODER_SPI_BAUDRATE": 0x0107,
    "ON_BOARD_ENCODER_DIR": 0x0108,
    "ON_BOARD_ENCODER_OFFSET": 0x0109,
    "EXTERNAL_ENCODER_ENABLE": 0x010A,
    "EXTERNAL_ENCODER_TYPE": 0x010B,
    "EXTERNAL_ENCODER_SPI_BAUDRATE": 0x010C,
    "EXTERNAL_ENCODER_DIR": 0x010D,
    "EXTERNAL_ENCODER_OFFSET": 0x010E,
    "MOTOR_CONTROL_IS_USE_SENSORLESS": 0x010F,
    "MOTOR_CONTROL_CALIB_CURRENT": 0x0110,
    "MOTOR_LIMIT_MAX_PHASE_RESISTANCE": 0x0111,
    "MOTOR_LIMIT_MAX_PHASE_INDUCTANCE": 0x0112,
    "MOTOR_LIMIT_MAX_CALIB_DUTY": 0x0113,
    "MOTOR_CONTROL_CURRENT_OUTPUT_LIMIT": 0x0117,
    "MOTOR_LIMIT_MAX_PHASE_CURRENT": 0x0118,
    "MOTOR_LIMIT_MIN_VBUS": 0x0119,
    "MOTOR_LIMIT_MAX_VBUS": 0x011A,
    "MOTOR_CONTROL_SPEED_OUTPUT_LIMIT": 0x011B,
    "MOTOR_LIMIT_MAX_SPEED": 0x011C,
    "MOTOR_LIMIT_MAX_TEMP": 0x011D,
    "CANMSG_NODE_ID": 0x011E,
    "CANMSG_BAUDRATE": 0x011F,
    "MOTOR_LIMIT_CAN_HB_TIMEOUT": 0x0120,
    "MOTOR_CONTROL_IS_USE_CURRENT_DECOUPLING": 0x0121,
    "MOTOR_CONTROL_IS_USE_MTPA_FW": 0x0122,
    # Historical IQ_REF and current IS_REF are distinct wire IDs.
    "MOTOR_CONTROL_IQ_REF": 0x0123,
    "MOTOR_CONTROL_ID_KP": 0x0124,
    "MOTOR_CONTROL_ID_KI": 0x0125,
    "MOTOR_CONTROL_IQ_KP": 0x0126,
    "MOTOR_CONTROL_IQ_KI": 0x0127,
    "MOTOR_CONTROL_CURRENT_BANDWIDTH": 0x0128,
    "MOTOR_CONTROL_SPEED_REF": 0x0129,
    "MOTOR_CONTROL_SPEED_KP": 0x012A,
    "MOTOR_CONTROL_SPEED_KI": 0x012B,
    "MOTOR_CONTROL_IS_USE_SPEED_RAMP": 0x012C,
    "MOTOR_CONTROL_SPEED_ACC": 0x012D,
    "MOTOR_CONTROL_SPEED_DEC": 0x012E,
    "MOTOR_CONTROL_POS_REF": 0x012F,
    "EXTERNAL_ENCODER_ZERO_COUNT": 0x0130,
    "MOTOR_CONTROL_POS_KP": 0x0131,
    "MOTOR_CONTROL_POS_KD": 0x0132,
    "MOTOR_CONTROL_POS_ACC": 0x0133,
    "MOTOR_CONTROL_POS_DEC": 0x0134,
    "MOTOR_CONTROL_IS_REF": 0x0135,
    "MOTOR_CONTROL_FW_MARGIN": 0x0136,
    "MOTOR_CONTROL_FW_BW": 0x0138,
    "MOTOR_CONTROL_FW_MAX_CURRENT": 0x0152,
    "MTPA_ID_MTPA": 0x0139,
    "FW_DID": 0x013A,
    "FW_US_MAG": 0x013B,
    "FW_IQ_LIM": 0x013C,
    "MOTOR_CONTROL_SL_IF_SPEED": 0x013D,
    "MOTOR_CONTROL_SL_IF_LOCK": 0x013E,
    "MOTOR_CONTROL_SL_IF_RAMP": 0x013F,
    "MOTOR_CONTROL_SL_REDRAG_HYST": 0x0143,
    # Sweep settings remain RAM-only; catalog membership does not persist them.
    "ANALYSIS_IQ_REF_DC": 0x0144,
    "ANALYSIS_IQ_REF_SIN": 0x0145,
    "ANALYSIS_ID_REF_DC": 0x0153,
    "ANALYSIS_ID_REF_SIN": 0x0154,
    "ANALYSIS_SPEED_REF_DC": 0x0146,
    "ANALYSIS_SPEED_REF_SIN": 0x0147,
    "ANALYSIS_CURRENT_F_START": 0x0148,
    "ANALYSIS_CURRENT_F_END": 0x0149,
    "ANALYSIS_CURRENT_POINTS": 0x014A,
    "ANALYSIS_CURRENT_SETTLE": 0x014B,
    "ANALYSIS_CURRENT_INTEG": 0x014C,
    "ANALYSIS_SPEED_F_START": 0x014D,
    "ANALYSIS_SPEED_F_END": 0x014E,
    "ANALYSIS_SPEED_POINTS": 0x014F,
    "ANALYSIS_SPEED_SETTLE": 0x0150,
    "ANALYSIS_SPEED_INTEG": 0x0151,
    "MOTOR_CONTROL_IS_USE_ANTICOGGING": 0x0155,
    "ANTICOGGING_VALID": 0x0156,
}


# USB PARAM ID -> (even CAN parameter ID, three ASCII characters for UART).
# Keep legacy CAN pairs 0x90..0x93 free. Sweep and calibration status settings use USB only.
BUS_ADDRESSES = {
    0x0100: (0x08, "pol"),  # pol
    0x0101: (0x86, "mrs"),  # Rs
    0x0102: (0x88, "mld"),  # Ld
    0x0103: (0x8A, "mlq"),  # Lq
    0x0104: (0x8C, "mfx"),  # Flux
    0x0105: (0x0A, "e1e"),  # enc1_enable
    0x0106: (0x0C, "e1t"),  # enc1_type
    0x0107: (0x0E, "e1b"),  # enc1_spi
    0x0108: (0x10, "e1d"),  # enc1_dir
    0x0109: (0x12, "e1o"),  # enc1_ofs
    0x010A: (0x14, "e2e"),  # enc2_enable
    0x010B: (0x16, "e2t"),  # enc2_type
    0x010C: (0x18, "e2b"),  # enc2_spi
    0x010D: (0x1A, "e2d"),  # enc2_dir
    0x010E: (0x1C, "e2o"),  # enc2_ofs
    0x010F: (0x1E, "sle"),  # sensorless
    0x0110: (0x28, "ica"),  # i_cal
    0x0111: (0x2A, "rsl"),  # rs_limit
    0x0112: (0x2C, "lsl"),  # l_limit
    0x0113: (0x2E, "mcd"),  # duty_limit
    0x0117: (0x30, "iol"),  # i_out_limit
    0x0118: (0x32, "iph"),  # i_max
    0x0119: (0x34, "vmi"),  # v_min
    0x011A: (0x36, "vma"),  # v_max
    0x011B: (0x38, "sol"),  # spd_out_limit
    0x011C: (0x3A, "msl"),  # spd_max
    0x011D: (0x3C, "tma"),  # t_max
    0x011E: (0x3E, "cid"),  # can_id
    0x011F: (0x40, "cbr"),  # can_br
    0x0120: (0x42, "chb"),  # can_hb
    0x0121: (0x44, "dqe"),  # dq_decouple
    0x0155: (0x46, "acg"),  # anticogging
    0x0122: (0x48, "mtp"),  # mtpa_fw
    0x0124: (0x50, "idp"),  # id_kp
    0x0125: (0x52, "idi"),  # id_ki
    0x0126: (0x54, "iqp"),  # iq_kp
    0x0127: (0x56, "iqi"),  # iq_ki
    0x0128: (0x58, "cbw"),  # current_bw
    0x0129: (0x04, "s_s"),  # spd_set
    0x012A: (0x5A, "s_p"),  # spd_kp
    0x012B: (0x5C, "s_i"),  # spd_ki
    0x012C: (0x5E, "ren"),  # ramp_en
    0x012D: (0x60, "sac"),  # spd_acc
    0x012E: (0x62, "sde"),  # spd_dec
    0x012F: (0x06, "p_s"),  # pos_set
    0x0130: (0x64, "pzp"),  # pos_zero
    0x0131: (0x66, "p_p"),  # pos_kp
    0x0132: (0x68, "p_d"),  # pos_kd
    0x0133: (0x6A, "pac"),  # pos_acc
    0x0134: (0x6C, "pde"),  # pos_dec
    0x0135: (0x02, "i_s"),  # i_set
    0x0136: (0x4C, "fvm"),  # fw_margin
    0x0138: (0x4E, "fwb"),  # fw_bw
    0x013D: (0x20, "ifs"),  # if_speed
    0x013E: (0x22, "ifl"),  # if_lock
    0x013F: (0x24, "ifr"),  # if_ramp
    0x0143: (0x26, "ifh"),  # if_redrag
    0x0152: (0x4A, "fwi"),  # fw_max_current
}


def read_rows(workbook: Path):
    with zipfile.ZipFile(workbook) as archive:
        strings_xml = ET.fromstring(archive.read("xl/sharedStrings.xml"))
        shared = [
            "".join(node.text or "" for node in item.iter(f"{{{NS}}}t"))
            for item in strings_xml.findall(f"{{{NS}}}si")
        ]
        sheet = ET.fromstring(archive.read("xl/worksheets/sheet1.xml"))

    for row in sheet.findall(f".//{{{NS}}}row"):
        values = {}
        for cell in row.findall(f"{{{NS}}}c"):
            value = cell.find(f"{{{NS}}}v")
            text = "" if value is None else value.text or ""
            if cell.attrib.get("t") == "s" and text:
                text = shared[int(text)]
            values[cell.attrib["r"][0]] = text
        yield int(row.attrib["r"]), values


def precision(format_text: str) -> int:
    match = re.search(r"显示(\d+)位", format_text)
    if match:
        return int(match.group(1))
    if "整数" in format_text:
        return 0
    return 0


def range_values(text: str):
    text = text.replace("~", "-").replace("；", ";")
    if ";" in text:
        parts = [part.strip() for part in text.split(";") if part.strip()]
        ranges = [range_values(part) for part in parts]
        ranges = [item for item in ranges if item is not None]
        if not ranges:
            return None
        return min(item[0] for item in ranges), max(item[1] for item in ranges)
    match = re.fullmatch(r"\s*(-?\d+(?:\.\d+)?)\s*-\s*(-?\d+(?:\.\d+)?)\s*", text)
    if not match:
        return None
    return float(match.group(1)), float(match.group(2))


def identifier(field: str) -> str:
    name = field
    name = re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", name)
    result = re.sub(r"[^A-Za-z0-9]+", "_", name).strip("_").upper()
    return ("Param_" + result) if result and result[0].isdigit() else result


def load_catalog(workbook: Path):
    entries = []
    seen = {}
    section = ""
    for row_number, values in read_rows(workbook):
        name = values.get("A", "")
        field = values.get("I", "")
        if name.startswith(("参数 /", "调试 /", "分析 /")):
            section = name.split("/", 1)[1].strip()
            continue
        if row_number <= 3 or not name or not field:
            continue
        if field == "MotorLimit.max_phase_current" and name == "Max Phase Inductance":
            field = "MotorLimit.max_phase_inductance"
        if field in seen:
            continue
        if "/" in field and all(part.strip() in seen for part in field.split("/") if part.strip()):
            continue
        seen[field] = len(entries)
        bounds = range_values(values.get("B", ""))
        explicit_id = re.search(r"0x([0-9A-Fa-f]+)", field)
        known_ids = {
            "MotorControl.motor_pole_pairs": 0x0100,
            "MotorControl.motor_phase_resistance": 0x0101,
            "MotorControl.motor_d_inductance": 0x0102,
            "MotorControl.motor_q_inductance": 0x0103,
            "MotorControl.motor_flux": 0x0104,
            "OnBoard_Encoder.enable": 0x0105, "OnBoard_Encoder.type": 0x0106,
            "OnBoard_Encoder.spi_baudrate": 0x0107, "OnBoard_Encoder.dir": 0x0108,
            "OnBoard_Encoder.offset": 0x0109, "External_Encoder.enable": 0x010A,
            "External_Encoder.type": 0x010B, "External_Encoder.spi_baudrate": 0x010C,
            "External_Encoder.dir": 0x010D, "External_Encoder.offset": 0x010E,
            "MotorControl.isUseSensorless": 0x010F, "MotorControl.calib_current": 0x0110,
            "MotorLimit.max_phase_resistance": 0x0111, "MotorLimit.max_phase_inductance": 0x0112,
            "MotorLimit.max_calib_duty": 0x0113,
            "MotorControl.current_output_limit": 0x0117, "MotorLimit.max_phase_current": 0x0118,
            "MotorLimit.min_vbus": 0x0119, "MotorLimit.max_vbus": 0x011A,
            "MotorControl.speed_output_limit": 0x011B, "MotorLimit.max_speed": 0x011C,
            "MotorLimit.max_temp": 0x011D, "CANMsg.node_id": 0x011E,
            "CANMsg.baudrate": 0x011F, "MotorLimit.can_hb_timeout": 0x0120,
            "MotorControl.isUseCurrentDecoupling": 0x0121,
            "MotorControl.isUseAnticogging": 0x0155,
            "MotorControl.isUseMTPA_FW": 0x0122,
            "MotorControl.fw_max_current": 0x0152, "MotorControl.fw_margin": 0x0136,
            "MotorControl.fw_bw": 0x0138,
            "MotorControl.iqRef": 0x0123, "MotorControl.is_ref": 0x0135,
            "MotorControl.id_Kp": 0x0124, "MotorControl.id_Ki": 0x0125,
            "MotorControl.iq_Kp": 0x0126, "MotorControl.iq_Ki": 0x0127,
            "MotorControl.current_bandwidth": 0x0128, "MotorControl.speed_ref": 0x0129,
            "MotorControl.speed_Kp": 0x012A, "MotorControl.speed_Ki": 0x012B,
            "MotorControl.isUseSpeedRamp": 0x012C, "MotorControl.speed_Acc": 0x012D,
            "MotorControl.speed_Dec": 0x012E, "MotorControl.pos_ref": 0x012F,
            "External_Encoder.zero_count": 0x0130, "MotorControl.pos_Kp": 0x0131,
            "MotorControl.pos_Kd": 0x0132, "MotorControl.pos_Acc": 0x0133,
            "MotorControl.pos_Dec": 0x0134, "MotorControl.sl_if_speed": 0x013D,
            "MotorControl.sl_if_lock": 0x013E, "MotorControl.sl_if_ramp": 0x013F,
            "MotorControl.sl_redrag_hyst": 0x0143,
            "AntiCogging.valid": 0x0156,
            "MotorControl.speed_PI_rate": 0x8030,
            "上位机计算（Current fc）": 0x803C,
            "上位机选择（SWEEP_MODE_CURRENT_ID / SWEEP_MODE_CURRENT）": 0x803D,
            "上位机计算（Current PM）": 0x803E,
            "上位机计算（Speed PM）": 0x803F,
            "上位机计算（Speed fc）": 0x8040,
            "上位机计算（Current Loop Bandwidth）": 0x8041,
            "上位机计算（Speed Loop Bandwidth）": 0x8042,
        }
        # Rows such as the host-computed bandwidth result and the reserved PI
        # weight remain in the workbook for documentation but have no runtime
        # PARAM ID. Keep them unique and outside the firmware catalog.
        item_id = int(explicit_id.group(1), 16) if explicit_id else known_ids.get(field, 0x8000 + len(entries))
        entries.append(
            {
                "id": item_id,
                "name": name,
                "field": field,
                "section": section,
                "default": values.get("C", ""),
                "unit": values.get("D", ""),
                "format": values.get("F", ""),
                "decimals": precision(values.get("F", "")),
                "range": values.get("B", ""),
                "minimum": "" if bounds is None else f"{bounds[0]:g}",
                "maximum": "" if bounds is None else f"{bounds[1]:g}",
                "editable": values.get("H", "") == "是",
            }
        )
    return entries


def write_qt(entries, destination: Path) -> None:
    lines = [
        "#ifndef VECTORLINK_PARAMETER_CATALOG_H",
        "#define VECTORLINK_PARAMETER_CATALOG_H",
        "",
        "#include <QVector>",
        "#include <QString>",
        "#include <QtGlobal>",
        "",
        "namespace VectorLinkParameters {",
        "",
        "struct Descriptor",
        "{",
        "    quint16 id;",
        "    const char *name;",
        "    const char *field;",
        "    const char *section;",
        "    const char *defaultValue;",
        "    const char *unit;",
        "    const char *format;",
        "    double minimum;",
        "    double maximum;",
        "    bool hasRange;",
        "    int decimals;",
        "    bool editable;",
        "    int canId; // Even base ID, -1 if CAN is unavailable",
        "    const char *uartId;",
        "    quint16 outputLimitId = 0; // For references with a dynamic symmetric range",
        "};",
        "",
        "constexpr quint16 Mode = 0x0000;",
        "constexpr quint16 Error = 0x004C;",
        "",
    ]
    for item in entries:
        lines.append(f"constexpr quint16 {identifier(item['field']).title().replace('_', '')} = 0x{item['id']:04X};")
    lines.extend(["", "const QVector<Descriptor> &all();", "", "} // namespace VectorLinkParameters", "", "#endif"])
    destination.with_suffix(".h").write_text("\n".join(lines) + "\n", encoding="utf-8")

    cpp = [
        '#include "parameter_catalog.h"',
        "",
        "namespace VectorLinkParameters {",
        "",
        "const QVector<Descriptor> &all()",
        "{",
        "    static const QVector<Descriptor> values = {",
    ]
    for item in entries:
        minimum = item["minimum"] or "0.0"
        maximum = item["maximum"] or "0.0"
        can_id, uart_id = BUS_ADDRESSES.get(item["id"], (-1, ""))
        limit_id = {"[-i_out_limit,i_out_limit]": 0x0117,
                    "[-spd_out_limit,spd_out_limit]": 0x011B}.get(item["range"])
        cpp.append(
            "        {0x%04X, \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", %s, %s, %s, %d, %s, %s, \"%s\"%s},"
            % (
                item["id"], item["name"].replace('"', '\\"'), item["field"], item["section"],
                item["default"].replace('"', '\\"'), item["unit"], item["format"], minimum,
                maximum, "true" if item["minimum"] else "false", item["decimals"],
                "true" if item["editable"] else "false",
                f"0x{can_id:02X}" if can_id >= 0 else "-1", uart_id,
                f", 0x{limit_id:04X}" if limit_id else "",
            )
        )
    cpp.extend(["    };", "    return values;", "}", "", "} // namespace VectorLinkParameters", ""])
    destination.with_suffix(".cpp").write_text("\n".join(cpp), encoding="utf-8")


def write_firmware(entries, destination: Path) -> None:
    definitions = dict(FIRMWARE_PROTOCOL_IDS)
    for item in entries:
        name = identifier(item["field"])
        item_id = item["id"]
        if name in definitions and definitions[name] != item_id:
            raise ValueError(f"Firmware parameter {name} changed wire ID: "
                             f"0x{definitions[name]:04X} -> 0x{item_id:04X}")
        if item_id >= 0x8000:
            continue  # Host-only documentation/computed values.
        if item_id not in definitions.values():
            definitions[name] = item_id

    lines = [
        "#ifndef VECTORLINK_PARAMETER_CATALOG_FW_H",
        "#define VECTORLINK_PARAMETER_CATALOG_FW_H",
        "",
        "#include <stdint.h>",
        "",
        "/* Generated by scripts/generate_parameter_catalog.py; do not edit. */",
        "#define VL_PARAM_MODE 0x0000U",
        "#define VL_PARAM_ERROR 0x004CU",
        "",
    ]
    for name, item_id in definitions.items():
        lines.append(f"#define VL_PARAM_{name} 0x{item_id:04X}U")
    lines.extend(["", "#endif"])
    destination.write_text("\n".join(lines) + "\n", encoding="utf-8")


ROOT = Path(__file__).resolve().parents[1]
SNAPSHOT = ROOT / "protocol/parameters.json"


def read_snapshot():
    return json.loads(SNAPSHOT.read_text(encoding="utf-8"))


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workbook", nargs="?", type=Path, help="Import a workbook and update the JSON snapshot")
    parser.add_argument("--firmware", type=Path, help="Also generate the specified firmware header")
    args = parser.parse_args()
    entries = load_catalog(args.workbook) if args.workbook else read_snapshot()
    if not entries or len({row["id"] for row in entries}) != len(entries):
        parser.error("empty catalog or duplicate parameter IDs")
    if args.firmware:
        write_firmware(entries, args.firmware)
    if args.workbook:
        SNAPSHOT.write_text(json.dumps(entries, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    write_qt(entries, ROOT / "src/parameters/parameter_catalog")
    print(f"generated {len(entries)} unique parameters")


if __name__ == "__main__":
    main()
