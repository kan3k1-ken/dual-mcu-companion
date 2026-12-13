"""Real USB service/crypto against existing SDK owner fixtures; no hardware claim."""
import ctypes as C
import importlib.util
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("pair_fixture", ROOT / "artifacts/s3/joint-ota-coordinator-20260906/test_pair_commission.py")
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)

class Observation(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        m.USBTests.setUpClass.__func__(cls)
        for dll in (cls.dll, cls.off, cls.console):
            dll.companion_s3_pair_usb_observe.argtypes = [C.c_uint32] * 3
    setUp = m.USBTests.setUp
    take = m.USBTests.take
    send = m.USBTests.send
    command = m.USBTests.command

    def observe(self, now=1000, stage=1, gate=37):
        self.dll.companion_s3_pair_usb_observe(now, stage, gate)

    def test_startup_and_periodic_status_never_program_or_restart(self):
        self.observe()
        row = json.loads(self.take())
        self.assertEqual((row["event"], row["boot_stage"], row["gate"], row["rx"]),
                         ("s3_cota_maintenance", 1, 37, 0))
        self.observe(1200)
        self.assertEqual(self.take(), b"")
        self.observe(6000)
        self.assertEqual(json.loads(self.take())["reason"], 0)
        self.observe(6001, 2)
        self.assertEqual(json.loads(self.take())["boot_stage"], 2)
        self.assertEqual(self.dll.us_effects(), 0)
        self.assertEqual(self.dll.us_restarts(), 0)

    def test_one_blocked_probe_status_then_genuine_crypto_exchange(self):
        self.observe(); self.take()
        self.dll.us_fault(1)
        self.assertTrue(self.send(self.probe))
        self.assertEqual(self.take(), b"")
        self.dll.us_poll(1500)
        row = json.loads(self.take())
        self.assertEqual((row["reason"], row["rx"]), (1, 24))
        self.dll.us_poll(1600)
        self.assertEqual(self.take(), b"")
        self.assertEqual(self.dll.us_effects(), 0)
        self.dll.us_fault(0)
        self.dll.us_poll(1601)
        hello = self.take()
        command = m.wire.prepare_command(hello, self.public, "s3", self.source,
                    self.probe[4:20], self.secret, self.private)
        self.now = 1601
        self.send(command.packet)
        self.assertTrue(command.verify_result(self.take())["durableCopiesVerified"])
        self.assertEqual(self.dll.us_effects(), 2)

    def test_status_cannot_split_pending_authenticated_result(self):
        command = self.command()
        self.observe(1200, 9)
        self.assertEqual(self.take(), b"")
        self.send(command.packet)
        self.assertTrue(command.verify_result(self.take())["durableCopiesVerified"])
        self.assertEqual(self.dll.us_restarts(), 1)

    def test_default_off_and_console_refuse_observation_effects(self):
        for dll in (self.off, self.console):
            dll.us_reset()
            self.assertFalse(dll.us_init())
            dll.companion_s3_pair_usb_observe(1000, 1, 0xffffffff)
            out = (C.c_ubyte * 2048)()
            self.assertEqual(dll.us_take(out, len(out)), 0)
            self.assertEqual(dll.us_effects(), 0)
            self.assertEqual(dll.us_driver_calls(), 0)

if __name__ == "__main__":
    unittest.main(verbosity=2)
