"""Normalize Vector Link parameter names and correct the known field typo.

The workbook is edited as an XLSX package with only the Python standard
library so its formatting and worksheet structure remain untouched.
"""

from __future__ import annotations

import copy
import re
import shutil
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET


NS = "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
REL_NS = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
MC_NS = "http://schemas.openxmlformats.org/markup-compatibility/2006"
X14AC_NS = "http://schemas.microsoft.com/office/spreadsheetml/2009/9/ac"
XR_NS = "http://schemas.microsoft.com/office/spreadsheetml/2014/revision"
XR2_NS = "http://schemas.microsoft.com/office/spreadsheetml/2015/revision2"
XR3_NS = "http://schemas.microsoft.com/office/spreadsheetml/2016/revision3"
ET.register_namespace("", NS)
ET.register_namespace("r", REL_NS)
ET.register_namespace("mc", MC_NS)
ET.register_namespace("x14ac", X14AC_NS)
ET.register_namespace("xr", XR_NS)
ET.register_namespace("xr2", XR2_NS)
ET.register_namespace("xr3", XR3_NS)


def serialize_ooxml(root: ET.Element, original_xml: bytes) -> bytes:
    """Serialize ElementTree while preserving unused root xmlns declarations."""
    original_text = original_xml.decode("utf-8", errors="replace")
    orig_open = re.search(r"<([A-Za-z_][\w:.-]*)\b([^>]*)>", original_text)
    orig_xmlns = {}
    if orig_open:
        for prefix, uri in re.findall(r'\bxmlns:([A-Za-z_][\w.-]*)="([^"]+)"', orig_open.group(2)):
            orig_xmlns[prefix] = uri

    body = ET.tostring(root, encoding="unicode")
    if orig_xmlns:
        new_open = re.match(r"(<[A-Za-z_][\w:.-]*\b)([^>]*)(>)", body)
        if new_open:
            attrs = new_open.group(2)
            extra = "".join(
                f' xmlns:{prefix}="{uri}"'
                for prefix, uri in orig_xmlns.items()
                if f"xmlns:{prefix}=" not in attrs
            )
            body = new_open.group(1) + attrs + extra + new_open.group(3) + body[new_open.end():]
    return ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\r\n' + body).encode("utf-8")


def local_text(si: ET.Element) -> str:
    return "".join(node.text or "" for node in si.iter(f"{{{NS}}}t"))


def set_si_text(si: ET.Element, text: str) -> None:
    text_nodes = list(si.iter(f"{{{NS}}}t"))
    if not text_nodes:
        run = ET.SubElement(si, f"{{{NS}}}t")
        run.text = text
        return
    text_nodes[0].text = text
    for node in text_nodes[1:]:
        node.text = ""


def title_word(word: str) -> str:
    # Preserve established technical abbreviations.
    upper = {"spi": "SPI", "can": "CAN", "id": "ID", "dq": "DQ", "mtpa": "MTPA"}
    if word.lower() in upper:
        return upper[word.lower()]
    if not word:
        return word
    return word[:1].upper() + word[1:]


def title_name(value: str) -> str:
    if value.startswith(("参数 /", "调试 /")):
        prefix, sep, rest = value.partition("/")
        parts = [title_word(part) for part in rest.strip().split()]
        return f"{prefix.strip()} / {' '.join(parts)}"
    result = []
    for token in value.split(" "):
        if "/" in token:
            pieces = token.split("/")
            result.append("/".join(title_word(piece) for piece in pieces))
        else:
            result.append(title_word(token))
    return " ".join(result)


def main(path: Path) -> None:
    with zipfile.ZipFile(path, "r") as source:
        entries = {name: source.read(name) for name in source.namelist()}

    strings = ET.fromstring(entries["xl/sharedStrings.xml"])
    worksheet = ET.fromstring(entries["xl/worksheets/sheet1.xml"])
    shared = [node for node in strings.findall(f"{{{NS}}}si")]
    by_text = {local_text(node): index for index, node in enumerate(shared)}

    def remap_cell(cell: ET.Element, value: str) -> None:
        old_index = int(cell.find(f"{{{NS}}}v").text)
        old_text = local_text(shared[old_index])
        if old_text == value:
            return
        new_index = by_text.get(value)
        if new_index is None:
            clone = copy.deepcopy(shared[old_index])
            set_si_text(clone, value)
            strings.append(clone)
            shared.append(clone)
            new_index = len(shared) - 1
            by_text[value] = new_index
        cell.find(f"{{{NS}}}v").text = str(new_index)

    for row in worksheet.findall(f".//{{{NS}}}row"):
        row_number = int(row.attrib["r"])
        for cell in row.findall(f"{{{NS}}}c"):
            ref = cell.attrib.get("r", "")
            if not ref.startswith("A") or row_number < 4 or cell.attrib.get("t") != "s":
                continue
            value = local_text(shared[int(cell.find(f"{{{NS}}}v").text)])
            remap_cell(cell, title_name(value))

        # The table's field mapping has a typo for Max Phase Inductance.
        if row_number == 27:
            for cell in row.findall(f"{{{NS}}}c"):
                if cell.attrib.get("r") == "I27" and cell.attrib.get("t") == "s":
                    remap_cell(cell, "MotorLimit.max_phase_inductance")

    strings.attrib["uniqueCount"] = str(len(shared))
    entries["xl/sharedStrings.xml"] = serialize_ooxml(strings, entries["xl/sharedStrings.xml"])
    entries["xl/worksheets/sheet1.xml"] = serialize_ooxml(worksheet, entries["xl/worksheets/sheet1.xml"])

    temp = path.with_suffix(path.suffix + ".tmp")
    with zipfile.ZipFile(temp, "w", zipfile.ZIP_DEFLATED) as target:
        for name, payload in entries.items():
            target.writestr(name, payload)
    shutil.move(temp, path)


if __name__ == "__main__":
    workbook = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "Vector_Link_参数表.xlsx"
    main(workbook)
