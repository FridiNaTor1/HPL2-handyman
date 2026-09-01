#!/usr/bin/env python3

from __future__ import annotations

import contextlib
import importlib.util
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock


SCRIPT = Path(__file__).resolve().parents[1] / "vita-devlink.py"
GAME_DEVLINK_SOURCE = SCRIPT.parents[3] / "amnesia/src/game/LuxVitaDevLink.cpp"
SPEC = importlib.util.spec_from_file_location("vita_devlink", SCRIPT)
assert SPEC is not None and SPEC.loader is not None
devlink = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = devlink
SPEC.loader.exec_module(devlink)


class VitaDevLinkViewTest(unittest.TestCase):
    def test_required_view_is_validated_and_canonicalized(self) -> None:
        self.assertEqual(
            "54 -3.95 5.75 -1.5708 0",
            devlink.safe_setview_arguments("54 -3.95 5.75 -1.5708 0"),
        )

    def test_optional_roll_and_fov_are_a_pair(self) -> None:
        self.assertEqual(
            "0.220236 0.0990528 -1.08751 -3.14159 0 0.125 1.1",
            devlink.safe_setview_arguments(
                "0.220236 0.0990528 -1.08751 -3.14159 0 0.125 1.1"
            ),
        )
        with self.assertRaisesRegex(ValueError, "optionally roll fov"):
            devlink.safe_setview_arguments("0 0 0 0 0 0")

    def test_non_finite_and_non_decimal_values_are_rejected(self) -> None:
        for value in ("nan", "inf", "-inf", "0x1p0", "1_0", "1e1000"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                devlink.safe_setview_arguments(f"{value} 0 0 0 0")

    def test_ranges_are_bounded(self) -> None:
        invalid = (
            "10000.1 0 0 0 0",
            "0 0 0 12.57 0",
            "0 0 0 0 1.23",
            "0 0 0 0 0 0 0.09",
            "0 0 0 0 0 0 3.01",
        )
        for arguments in invalid:
            with self.subTest(arguments=arguments), self.assertRaises(ValueError):
                devlink.safe_setview_arguments(arguments)

    def test_control_whitespace_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "printable ASCII"):
            devlink.safe_setview_arguments("0\t0 0 0 0")


class VitaDevLinkPhysicsCadenceTest(unittest.TestCase):
    def test_supported_rates_map_to_fixed_wire_commands(self) -> None:
        self.assertEqual("PHYSICS 30", devlink.physics_wire_command("30"))
        self.assertEqual("PHYSICS 60", devlink.physics_wire_command("60"))

    def test_other_or_noncanonical_rates_are_rejected(self) -> None:
        for value in ("", "0", "29", "120", "30 ", "+30", "thirty"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                devlink.physics_wire_command(value)

    def test_telemetry_cadence_is_labeled_and_legacy_defaults_to_60(self) -> None:
        self.assertEqual(30, devlink.telemetry_newton_hz({"newton_hz": 30}))
        self.assertEqual(60, devlink.telemetry_newton_hz({"newton_hz": 60}))
        self.assertEqual(60, devlink.telemetry_newton_hz({}))

    def test_invalid_telemetry_cadence_is_rejected(self) -> None:
        for value in (False, 0, 29, 120, 30.0, "30"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                devlink.telemetry_newton_hz({"newton_hz": value})


class VitaDevLinkVsyncWaitTest(unittest.TestCase):
    def test_supported_states_map_to_fixed_wire_commands(self) -> None:
        self.assertEqual("VSYNC ON", devlink.vsync_wire_command("on"))
        self.assertEqual("VSYNC OFF", devlink.vsync_wire_command("off"))

    def test_other_or_noncanonical_states_are_rejected(self) -> None:
        for value in ("", "0", "1", "ON", "Off", "false", "off "):
            with self.subTest(value=value), self.assertRaises(ValueError):
                devlink.vsync_wire_command(value)


class VitaDevLinkFrameCapTest(unittest.TestCase):
    def test_supported_states_map_to_fixed_wire_commands(self) -> None:
        self.assertEqual("FRAMECAP ON", devlink.framecap_wire_command("on"))
        self.assertEqual("FRAMECAP OFF", devlink.framecap_wire_command("off"))

    def test_other_or_noncanonical_states_are_rejected(self) -> None:
        for value in ("", "0", "1", "ON", "Off", "false", "off "):
            with self.subTest(value=value), self.assertRaises(ValueError):
                devlink.framecap_wire_command(value)


class VitaDevLinkRenderAbTest(unittest.TestCase):
    def test_supported_features_and_states_map_to_fixed_wire_commands(self) -> None:
        self.assertEqual(
            "TRANSLUCENT OFF",
            devlink.render_ab_wire_command("translucent", "off"),
        )
        self.assertEqual("GUI ON", devlink.render_ab_wire_command("gui", "on"))
        self.assertEqual(
            "DIRECTLIGHT OFF",
            devlink.render_ab_wire_command("directlight", "off"),
        )
        self.assertEqual(
            "LIGHTMATH ON",
            devlink.render_ab_wire_command("lightmath", "on"),
        )
        self.assertEqual("LOD ON", devlink.render_ab_wire_command("lod", "on"))
        self.assertEqual(
            "COMPOSITEGAMMA OFF",
            devlink.render_ab_wire_command("compositegamma", "off"),
        )
        self.assertEqual(
            "COMPOSITEPROBE ON",
            devlink.render_ab_wire_command("compositeprobe", "on"),
        )

    def test_unknown_features_and_noncanonical_states_are_rejected(self) -> None:
        for feature, state in (
            ("lights", "off"),
            ("direct_light", "off"),
            ("gui", "OFF"),
            ("gui", "0"),
            ("translucent", "off "),
            ("directlight", ""),
            ("lightmath", "enabled"),
            ("lod", "enabled"),
            ("compositegamma", "disabled"),
            ("compositeprobe", "ON"),
        ):
            with self.subTest(feature=feature, state=state), self.assertRaises(
                ValueError
            ):
                devlink.render_ab_wire_command(feature, state)

    def test_composite_controls_and_telemetry_are_wired_in_the_vita_peer(self) -> None:
        source = GAME_DEVLINK_SOURCE.read_text(encoding="utf-8")
        for token in (
            "mbCompositeGammaEnabled(true), mbCompositeProbeEnabled(false)",
            'asCommand == "COMPOSITEGAMMA ON"',
            'asCommand == "COMPOSITEPROBE ON"',
            "renderer->SetCompositeGammaEnabledForDiagnostics(enable)",
            "renderer->SetCompositeProbeEnabledForDiagnostics(enable)",
            '\\\"composite_pre_fence\\\":%u',
            '\\\"composite_fence\\\":%u',
            '\\\"composite_gamma\\\":%s',
            '\\\"composite_probe\\\":%s',
            '\\\"composite_active\\\":%s',
            '\\\"effects_composite\\\":%s',
            '\\\"internal_effects_resolve\\\":%s',
            "mbInternalEffectsResolve(false)",
            "mbInternalEffectsResolve.store(",
            "mbInternalEffectsResolve.load(std::memory_order_relaxed)",
            "renderer->GetLastInternalEffectsResolveForDiagnostics()",
            '\\\"screen_effects\\\":{\\\"radial_active\\\":%s',
            '\\\"radial_size\\\":%.4f',
            '\\\"wave_alpha\\\":%.4f',
            '\\\"zoom_alpha\\\":%.4f',
            '\\\"sepia_amount\\\":%.4f',
            '\\\"image_trail_amount\\\":%.4f',
            '\\\"image_trail_history_ready\\\":%s',
            '\\\"image_trail_history_needs_clear\\\":%s',
        ):
            with self.subTest(token=token):
                self.assertIn(token, source)


class VitaDevLinkDeployMessagingTest(unittest.TestCase):
    def test_apply_acknowledgement_is_reported_as_request_only(self) -> None:
        crc = 0x1234ABCD
        with tempfile.TemporaryDirectory() as temporary:
            session = object.__new__(devlink.Session)
            session.output = Path(temporary)
            session.sock = mock.Mock()
            session.sock.gettimeout.return_value = devlink.SOCKET_IO_TIMEOUT
            session.send_line = mock.Mock()
            session.wait_for = mock.Mock(
                side_effect=[f"STAGED {crc:08x}", f"ACCEPTED APPLY {crc:08x}"]
            )

            def prepare_update(_vpk: Path, output: Path) -> tuple[int, int]:
                output.write_bytes(b"archive")
                return 7, crc

            printed = io.StringIO()
            with mock.patch.object(devlink, "prepare_update", prepare_update):
                with contextlib.redirect_stdout(printed):
                    session.stage(Path(temporary) / "build.vpk", apply=True)

        session.send_line.assert_has_calls(
            [mock.call(f"UPDATE 7 {crc:08x}"), mock.call(f"APPLY {crc:08x}")]
        )
        output = printed.getvalue()
        self.assertIn(devlink.DEPLOY_CONFIRMATION_WARNING, output)
        self.assertIn(devlink.APPLY_ACCEPTED_NOTICE, output)
        self.assertIn("means only", output)
        self.assertNotIn("update was installed successfully", output.lower())


if __name__ == "__main__":
    unittest.main()
