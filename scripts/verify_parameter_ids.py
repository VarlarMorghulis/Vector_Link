"""Cross-check the guide, Qt parameter catalog, and STM32 wire addresses.

Run from the Vector_Link checkout with the sibling firmware and manual present.
This check reads the source files only. It does not connect to the controller.
"""
from pathlib import Path
import re
from tempfile import TemporaryDirectory

import generate_parameter_catalog as gen


ROOT = Path(__file__).resolve().parents[1]
COMM = ROOT.parent / "Vector_Mini_Firmware/Vector_Mini_ST_Firmware/Communication"
GUIDE = ROOT.parent / "Introduction/Vector_User Manual.md"


def read(path):
    return path.read_text(encoding="utf-8-sig")


def check_catalog():
    rows = gen.load_catalog(ROOT.parent / "Vector_Link_参数表.xlsx")
    assert rows == gen.read_snapshot(), "protocol/parameters.json is stale"
    with TemporaryDirectory() as tmp:
        catalog = Path(tmp) / "parameter_catalog"
        gen.write_qt(rows, catalog)
        gen.write_firmware(rows, Path(tmp) / "fw.h")
        for suffix in (".h", ".cpp"):
            generated = catalog.with_suffix(suffix)
            assert read(generated) == read(ROOT / "src/parameters" / generated.name), generated.name
        assert read(Path(tmp) / "fw.h") == read(COMM / "parameter_catalog.h")
    ids = [row["id"] for row in rows]
    assert len(ids) == len(set(ids))
    bus_ids = {r["id"] for r in rows if r["id"] < 0x8000 and not r["field"].startswith(("Sweep.", "AntiCogging."))}
    assert bus_ids == set(gen.BUS_ADDRESSES)
    return rows


def guide_entries(text, chapter):
    section = text.split(f"### {chapter}.1 ", 1)[1].split(f"### {chapter}.2 ", 1)[0]
    entries = {}
    for line in section.splitlines():
        if not line.startswith("|") or "0x" not in line:
            continue
        name, _, _, _, base, code = (c.strip(" *") for c in line.strip("|").split("|"))
        assert name not in entries and len(code) == 3, line
        entries[name] = (int(base, 16), code)
    explanations = section.split("参数解释：", 1)[1]
    bullets = re.findall(r"^\* (.+)$", explanations, re.M)
    names = [re.split(r"[：\s]", line, maxsplit=1)[0].strip("*") for line in bullets]
    assert names == list(entries), "Each parameter needs one explanation in table order"
    assert len({can for can, _ in entries.values()}) == len(entries)
    assert len({uart for _, uart in entries.values()}) == len(entries)
    return entries


def check_extended(rows, manual):
    """Compare the new Qt editor bindings, guide and power-on defaults."""
    parameters = read(ROOT / "src/app/mainwindow_parameters.cpp")
    editors = {}
    for name, value, key in re.findall(
            r'rangedRow\("(FW [^"]+)", "[^"]*", "([\d.]+)"[^;]+;\s*\w+\.paramId = (0x[\dA-F]+);',
            parameters):
        editors[int(key, 16)] = (name, float(value))
    defaults = read(COMM.parent / "Foc/foc_param.c")
    table = {}
    for line in manual.splitlines():
        if line.startswith("| **") and "0x" in line:
            name, _, bounds, value, can, _ = (c.strip(" *") for c in line.strip("|").split("|"))
            table[int(can, 16)] = (name, bounds, value)
    for row in rows:
        if row["id"] not in gen.BUS_ADDRESSES:
            continue
        can, _ = gen.BUS_ADDRESSES[row["id"]]
        if not row["field"].startswith("MotorControl.fw_"):
            continue
        name, bounds, value = table[can]
        field = row["field"].split()[0]
        assert field.split(".")[-1] == name, name
        assert editors[row["id"]] == (row["name"], float(value)), name
        assert float(value) == float(row["default"]), name
        if row["minimum"]:
            assert list(map(float, bounds[1:-1].split(","))) == [
                float(row["minimum"]), float(row["maximum"])], name
        match = re.search(re.escape(field) + r"\s*=\s*([\d.]+)[fU]?;", defaults)
        assert match and float(match[1]) == float(value), name


def main():
    rows = check_catalog()
    manual = read(GUIDE)
    entries = guide_entries(manual, 3)
    firmware_readme = read(COMM.parent / "README.md")
    assert guide_entries(firmware_readme, 2) == entries
    bandwidth = next(r for r in rows if r["field"] == "MotorControl.current_bandwidth")
    assert (bandwidth["minimum"], bandwidth["maximum"], bandwidth["default"]) == ("10", "1500", "100")
    for document in (manual, firmware_readme):
        line = next(line for line in document.splitlines() if line.startswith("| **current_bw** |"))
        assert "| [10,1500] | 100 |" in line
    check_extended(rows, manual)
    for name, limit, usb_id in (("i_set", "i_out_limit", 0x0135),
                                ("spd_set", "spd_out_limit", 0x0129)):
        bounds = f"[-{limit},{limit}]"
        assert next(r["range"] for r in rows if r["id"] == usb_id) == bounds
        assert bounds in next(l for l in manual.splitlines() if l.startswith(f"| {name} |"))
    examples = manual.split("### 3.2 ", 1)[1].split("### 3.3 ", 1)[0]
    for name, read_bit, count in [("pol", 0, 1), ("pol", 1, 2), ("vbus", 1, 2),
                                  ("fw_margin", 0, 1), ("fw_margin", 1, 2)]:
        frame_id = 0x200 | entries[name][0] | read_bit
        assert examples.count(f"0x{frame_id:03X}") == count, name
    uart = read(COMM / "interface_uart.c")
    can = read(COMM / "interface_can.c")
    proto = read(COMM / "protocol.c")
    vl = {k: int(v, 16) for k, v in re.findall(
        r"#define (VL_PARAM_\w+) (0x[\dA-F]+)U", read(COMM / "parameter_catalog.h"))}
    codes = {k: bytes.fromhex(v).decode("ascii") for k, v in re.findall(
        r"(UART_\w+)\s*=\s*0x([\dA-Fa-f]{6})", read(COMM / "interface_uart.h"))}
    assert len(set(codes.values())) == len(codes)
    serial = manual.split("### 3.3 ", 1)[1].split("## 四、", 1)[0]
    for code in re.findall(r"\\[rw]_(\w{3})", serial):
        assert code in codes.values(), code
    desc = {name: key for key, name in re.findall(r'\{(UART_\w+), "(\w+)"', uart)}
    uart_vl = dict(re.findall(r"case (UART_\w+): \*param_id = (VL_PARAM_\w+);", uart))
    enums = {k: int(v, 16) for k, v in re.findall(
        r"(CAN_(?:GET|SET)_\w+)\s*=\s*(0x[\dA-F]+)", read(COMM / "interface_can.h"))}
    block = can.split("CAN_VectorLinkParamIds[] =", 1)[1].split("};", 1)[0]
    can_vl = {2*i: v for i, v in enumerate(re.findall(r"VL_PARAM_\w+", block))}
    assert len(can_vl) * 2 == enums["CAN_SET_VBUS"]
    assert [base for base, _ in entries.values()] == list(range(0, 2 * len(entries), 2))
    for key, v in re.findall(r"case (CAN_SET_\w+): return (VL_PARAM_\w+);", can):
        assert enums[key] not in can_vl
        can_vl[enums[key]] = v
    status = {enums[k]-1: value for k, value in re.findall(
        r"case (CAN_GET_\w+): \*value = ([^;]+);", can)}
    assert {k for k, _ in entries.values()} == set(can_vl) | set(status)
    assert set(gen.BUS_ADDRESSES.values()) <= set(entries.values())
    for name, (base, code) in entries.items():
        assert base % 2 == 0 and base not in (0x90, 0x92), name
        assert base in enums.values() and base+1 in enums.values(), name
        key = desc[name]
        assert codes[key] == code, name
        if base in can_vl:
            param = can_vl[base]
            assert uart_vl[key] == param, name
            assert proto.count("case " + param + ":") >= 2, name
            if name != "mode":
                assert gen.BUS_ADDRESSES[vl[param]] == (base, code), name
        elif name != "error":
            assert f"case {key}: *value = {status[base]};" in uart, name
    analysis = manual.split("### 4.5 ", 1)[1].split("### 4.6 ", 1)[0]
    software = manual.split("## 三、", 1)[1].split("## 四、", 1)[0]
    assert "扫频" not in software
    for row in rows:
        if row["section"] in ("Current Test", "Speed Test"):
            assert row["id"] not in gen.BUS_ADDRESSES
            assert row["name"] in analysis and row["name"] not in software, row["name"]
    print(f"Verified {len(entries)} CAN/UART pairs and {len(rows)} Qt entries.")


if __name__ == "__main__":
    main()
