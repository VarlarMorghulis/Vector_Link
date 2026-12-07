"""Regression coverage for workbook regeneration of firmware protocol IDs."""

import re
import tempfile
import unittest
from pathlib import Path

from scripts.generate_parameter_catalog import load_catalog, write_firmware


class FirmwareCatalogTest(unittest.TestCase):
    def generate(self, entries):
        with tempfile.TemporaryDirectory() as directory:
            header = Path(directory) / "parameter_catalog.h"
            write_firmware(entries, header)
            return header.read_text(encoding="utf-8")

    def test_removed_workbook_rows_keep_protocol_ids(self):
        header = self.generate([])
        for name, value in {
            "MOTOR_CONTROL_IQ_REF": "0123",
            "MOTOR_CONTROL_IS_REF": "0135",
            "MOTOR_CONTROL_FW_MARGIN": "0136",
            "MOTOR_CONTROL_FW_MAX_CURRENT": "0152",
            "FW_IQ_LIM": "013C",
            "ANALYSIS_IQ_REF_DC": "0144",
            "ANALYSIS_SPEED_INTEG": "0151",
        }.items():
            self.assertIn(f"#define VL_PARAM_{name} 0x{value}U", header)

    def test_renamed_sweep_row_preserves_protocol_name_and_count(self):
        before = self.generate([])
        after = self.generate([{"field": "Sweep.iq_dc (0x0144)", "id": 0x0144}])
        self.assertIn("#define VL_PARAM_ANALYSIS_IQ_REF_DC 0x0144U", after)
        self.assertIn("#define VL_PARAM_SWEEP_IQ_DC_0X0144 0x0144U", after)
        pattern = r"#define VL_PARAM_TABLE_COUNT (\d+)U"
        self.assertEqual(re.search(pattern, before)[1], re.search(pattern, after)[1])

    def test_host_only_values_are_excluded(self):
        header = self.generate([{"field": "MotorControl.speed_PI_rate", "id": 0x8030}])
        self.assertNotIn("VL_PARAM_MOTOR_CONTROL_SPEED_PI_RATE", header)
        self.assertNotIn("0x8030", header)

    def test_conflicting_wire_id_is_rejected_before_writing(self):
        for value in (0x0123, 0x8030):
            with self.subTest(value=value), self.assertRaisesRegex(ValueError, "changed wire ID"):
                self.generate([{"field": "MotorControl.is_ref", "id": value}])

    def test_workbook_composite_encoder_calibration_fields_do_not_duplicate(self):
        workbook = Path(__file__).resolve().parents[2] / "Vector_Link_参数表.xlsx"
        if not workbook.exists():
            self.skipTest("Vector_Link_参数表.xlsx not present")
        entries = load_catalog(workbook)
        fields = [item["field"] for item in entries]
        self.assertIn("OnBoard_Encoder.dir", fields)
        self.assertIn("External_Encoder.dir", fields)
        self.assertNotIn("External_Encoder.dir / OnBoard_Encoder.dir", fields)
        self.assertNotIn("External_Encoder.offset / OnBoard_Encoder.offset", fields)

    def test_workbook_mtpa_fw_parameters_have_expected_wire_ids(self):
        workbook = Path(__file__).resolve().parents[2] / "Vector_Link_参数表.xlsx"
        if not workbook.exists():
            self.skipTest("Vector_Link_参数表.xlsx not present")
        entries = {item["field"]: item for item in load_catalog(workbook)}
        self.assertEqual(entries["MotorControl.fw_max_current"]["id"], 0x0152)
        self.assertEqual(entries["MotorControl.fw_margin"]["id"], 0x0136)
        self.assertEqual(entries["MotorControl.fw_bw"]["id"], 0x0138)


if __name__ == "__main__":
    unittest.main()
