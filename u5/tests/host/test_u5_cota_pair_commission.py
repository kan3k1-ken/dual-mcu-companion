"""Exact U5 production TinyCrypt vs independent same-PC host protocol, public fixtures only."""
import ctypes as C
import importlib.util
import json
import os
from pathlib import Path
import struct
import sys
import unittest

from cryptography.hazmat.primitives.asymmetric import ec

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/release-signing"))
import pair_commission_wire as wire
import pair_commission as host


def buf(data):
    return (C.c_ubyte * len(data)).from_buffer_copy(data)


class Commission(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dll = C.CDLL(os.environ["U5_PAIR_COMMISSION_DLL"])
        ptr = C.POINTER(C.c_ubyte)
        cls.dll.pc_begin.argtypes = [ptr, ptr, ptr, ptr]
        cls.dll.pc_apply.argtypes = [ptr, C.c_size_t, ptr]
        cls.dll.pc_now.argtypes = [C.c_uint32]
        v = json.loads((ROOT / "artifacts/integration/cota-pair-commission-host-20261024/public-test-vectors.json").read_text())
        cls.public = v["public"]
        cls.source = v["roles"]["u5"]["sourceSha256"]
        cls.secret = bytes.fromhex(v["pairKey"])
        cls.private = ec.derive_private_key(int(v["hostPrivateScalar"], 16), ec.SECP256R1())
        cls.probe = bytes.fromhex(v["probe"])
        p = cls.public
        cls.config = struct.pack("<I", p["generation"]) + b"".join(bytes.fromhex(p[k]) for k in
            ("keyId", "s3Mac", "u5Uid", "hostRecipientPoint", "bindingSha256"))

    def setUp(self):
        self.dll.pc_reset()

    def begin(self, config=None, probe=None):
        out = (C.c_ubyte * 239)()
        ok = self.dll.pc_begin(buf(config or self.config), buf(bytes.fromhex(self.source)), buf(probe or self.probe), out)
        return bool(ok), bytes(out)

    def command(self):
        ok, hello = self.begin()
        self.assertTrue(ok)
        return wire.prepare_command(hello, self.public, "u5", self.source, self.probe[4:20], self.secret, self.private)

    def apply(self, packet):
        out = (C.c_ubyte * 84)()
        ok = self.dll.pc_apply(buf(packet), len(packet), out)
        self.assertTrue(self.dll.pc_cleared())
        return bool(ok), bytes(out)

    def test_interop_two_copy_reload_exact_same_custody_retry(self):
        command = self.command(); ok, result = self.apply(command.packet)
        self.assertTrue(ok); self.assertEqual(command.verify_result(result)["result"], "installed")
        self.assertEqual(self.dll.pc_effects(), 2)
        command = self.command(); ok, result = self.apply(command.packet)
        self.assertTrue(ok); self.assertEqual(command.verify_result(result)["result"], "present")
        self.assertEqual(self.dll.pc_effects(), 2)

    def test_every_ciphertext_mutation_and_truncation_no_effect(self):
        for index in range(90):
            self.dll.pc_reset(); command = self.command()
            changed = bytearray(command.packet); changed[index] ^= 1
            ok, result = self.apply(changed); command.clear()
            self.assertFalse(ok); self.assertFalse(any(result)); self.assertEqual(self.dll.pc_effects(), 0)
        for length in range(90):
            self.dll.pc_reset(); command = self.command()
            self.assertFalse(self.apply(command.packet[:length])[0]); command.clear()
            self.assertEqual(self.dll.pc_effects(), 0)

    def test_every_public_pin_and_probe_mutation_refuses(self):
        for data, kind in ((self.config, "config"), (self.probe, "probe")):
            for index in range(len(data)):
                self.dll.pc_reset(); changed = bytearray(data); changed[index] ^= 1
                ok, hello = self.begin(**{kind: changed})
                self.assertFalse(ok); self.assertFalse(any(hello)); self.assertEqual(self.dll.pc_effects(), 0)

    def test_permission_clock_rng_revocation_and_expiry(self):
        for failure in (1, 2, 3, 4):
            self.dll.pc_reset(); self.dll.pc_fault(failure, 0)
            self.assertFalse(self.begin()[0]); self.assertEqual(self.dll.pc_effects(), 0)
        for failure in (1, 2):
            self.dll.pc_reset(); command = self.command(); self.dll.pc_fault(failure, 0)
            self.assertFalse(self.apply(command.packet)[0]); command.clear()
            self.assertEqual(self.dll.pc_effects(), 0)
        self.dll.pc_reset(); command = self.command(); self.dll.pc_now(6001)
        self.assertFalse(self.apply(command.packet)[0]); command.clear()
        self.dll.pc_reset(); self.dll.pc_now(0xfffffff0); command = self.command(); self.dll.pc_now(1)
        ok, result = self.apply(command.packet); self.assertTrue(ok); command.verify_result(result)

    def test_no_success_without_exact_readback_and_exact_partial_retry(self):
        for failure in (5, 6, 7, 8, 9):
            self.dll.pc_reset(); command = self.command(); self.dll.pc_fault(failure, 0)
            ok, result = self.apply(command.packet); self.assertTrue(ok)
            self.assertIn(result[5], (1, 4)); self.assertEqual(result[8:20], bytes(12))
            with self.assertRaises(ValueError): command.verify_result(result)
        self.dll.pc_reset(); command = self.command(); self.dll.pc_fault(6, 0)
        self.apply(command.packet); command.clear(); self.assertEqual(self.dll.pc_effects(), 1)
        self.dll.pc_fault(0, 0); command = self.command(); ok, result = self.apply(command.packet)
        self.assertTrue(ok); command.verify_result(result); self.assertEqual(self.dll.pc_effects(), 2)

    def test_every_guard_boundary_no_false_success(self):
        command = self.command(); ok, result = self.apply(command.packet)
        self.assertTrue(ok); command.verify_result(result); calls = self.dll.pc_checks()
        for boundary in range(3, calls + 1):
            self.dll.pc_reset(); command = self.command(); self.dll.pc_fault(10, boundary)
            ok, result = self.apply(command.packet)
            if ok:
                self.assertNotIn(result[5], (2, 3))
                with self.assertRaises(ValueError): command.verify_result(result)
            else:
                command.clear()

    def test_pending_exchange_not_displaced_command_consumed_once(self):
        command = self.command(); self.assertFalse(self.begin()[0])
        ok, result = self.apply(command.packet); self.assertTrue(ok); command.verify_result(result)
        self.assertFalse(self.apply(command.packet)[0]); self.assertEqual(self.dll.pc_effects(), 2)


class UART(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        Commission.setUpClass.__func__(cls)
        cls.dll = C.CDLL(os.environ["U5_PAIR_UART_ON_DLL"])
        cls.off = C.CDLL(os.environ["U5_PAIR_UART_OFF_DLL"])
        for dll in (cls.dll, cls.off):
            dll.us_input.argtypes = [C.POINTER(C.c_ubyte), C.c_size_t]
            dll.us_take.argtypes = [C.POINTER(C.c_ubyte), C.c_size_t]
            dll.us_take.restype = C.c_size_t
            dll.us_poll.argtypes = [C.c_uint32]

    def setUp(self):
        self.dll.us_reset(); self.assertTrue(self.dll.us_init())
        self.now = 1000

    def take(self):
        out = (C.c_ubyte * 1024)(); count = self.dll.us_take(out, len(out))
        return bytes(out[:count])

    def send(self, data):
        self.dll.us_input(buf(data), len(data)); self.dll.us_poll(self.now)

    def complete(self):
        self.assertTrue(self.dll.us_sending()); self.dll.us_complete(); self.dll.us_poll(self.now)
        return self.take()

    def command(self):
        self.send(self.probe); hello = self.complete()
        self.assertEqual(len(hello), 239)
        return wire.prepare_command(hello, self.public, "u5", self.source, self.probe[4:20], self.secret, self.private)

    def test_exact_uart_host_exchange_real_one_time_writer_restarts_after_tx(self):
        dll = self.dll
        class Stream:
            timeout = write_timeout = 0.1
            def write(self, data):
                dll.us_input(buf(data), len(data)); dll.us_poll(1000); return len(data)
            def read(self, count):
                if dll.us_sending(): dll.us_complete()
                dll.us_poll(1000)
                out = (C.c_ubyte * count)(); got = dll.us_take(out, count); return bytes(out[:got])
        with host.PairCustody(self.secret, self.private, self.public) as material:
            receipt = host.exchange(Stream(), material, "u5", self.source)
        self.assertTrue(receipt["durableCopiesVerified"])
        self.assertEqual(dll.us_effects(), 10); self.assertEqual(dll.us_restarts(), 1)

    def test_pending_owner_wait_fragmentation_and_tx_buffer_lifetime(self):
        self.dll.us_fault(1); self.send(b"noise" + self.probe[:11]); self.send(self.probe[11:])
        self.assertTrue(self.dll.us_busy()); self.assertFalse(self.dll.us_sending())
        self.dll.us_fault(0); self.dll.us_poll(self.now); hello = self.complete()
        command = wire.prepare_command(hello, self.public, "u5", self.source, self.probe[4:20], self.secret, self.private)
        self.send(command.packet[:13]); self.assertFalse(self.dll.us_sending())
        self.send(command.packet[13:]); self.assertTrue(self.dll.us_sending())
        self.assertEqual(self.dll.us_restarts(), 0)
        self.dll.us_poll(self.now + 1); self.assertTrue(self.dll.us_sending())
        command.verify_result(self.complete()); self.assertEqual(self.dll.us_restarts(), 1)

    def test_native_uid_source_counter_confirmation_rng_boot_swap_refusals(self):
        for failure in (2, 3, 4, 5, 6, 9, 12, 13):
            self.dll.us_reset(); self.assertTrue(self.dll.us_init()); self.dll.us_fault(failure)
            self.send(self.probe); self.dll.us_poll(6001)
            self.assertEqual(self.dll.us_effects(), 0); self.assertEqual(self.dll.us_restarts(), 0)

    def test_write_readback_uncertainty_has_no_success_or_restart(self):
        for failure in (7, 8):
            self.dll.us_reset(); self.assertTrue(self.dll.us_init()); command = self.command()
            self.dll.us_fault(failure); self.send(command.packet); result = self.complete()
            self.assertEqual(result[5], 4)
            with self.assertRaises(ValueError): command.verify_result(result)
            self.assertEqual(self.dll.us_restarts(), 0)

    def test_actual_main_gate_requires_current_generation_and_clean_local_owners(self):
        for failure in (15, 16, 17):
            self.dll.us_reset(); self.assertTrue(self.dll.us_init()); self.dll.us_fault(failure)
            self.send(self.probe); self.assertFalse(self.dll.us_sending())
            self.assertEqual(self.dll.us_effects(), 0)
        self.dll.us_reset(); self.assertTrue(self.dll.us_init()); self.dll.us_fault(18)
        self.send(self.probe); self.assertFalse(self.dll.us_sending())
        old = self.dll.us_generation(); self.dll.us_ack(old); self.dll.us_poll(1000)
        self.assertTrue(self.dll.us_sending())
        self.dll.us_poll(6001); self.assertFalse(self.dll.us_busy())
        self.now = 6002; self.send(self.probe)
        self.assertNotEqual(self.dll.us_generation(), old)
        self.assertFalse(self.dll.us_sending()); self.assertEqual(self.dll.us_effects(), 0)
        self.dll.us_ack(self.dll.us_generation()); self.dll.us_poll(6002)
        self.assertTrue(self.dll.us_sending())

    def test_expiry_irq_overrun_and_abort_failure_preserve_buffer_ownership(self):
        command = self.command(); self.dll.us_poll(6001); command.clear()
        self.assertFalse(self.dll.us_busy()); self.assertEqual(self.dll.us_effects(), 0)
        self.dll.us_reset(); self.assertTrue(self.dll.us_init()); self.send(bytes(200))
        self.assertFalse(self.dll.us_busy()); self.assertEqual(self.dll.us_effects(), 0)
        self.dll.us_reset(); self.assertTrue(self.dll.us_init()); self.send(self.probe)
        self.assertTrue(self.dll.us_sending()); self.dll.us_fault(11); self.dll.us_poll(6001)
        self.assertTrue(self.dll.us_sending()); self.assertTrue(self.dll.us_busy())
        self.dll.us_fault(0); self.dll.us_poll(6002)
        self.assertFalse(self.dll.us_sending()); self.assertFalse(self.dll.us_busy())

    def test_status_uses_same_tx_buffer_and_startup_yields_to_authenticated_pair(self):
        self.dll.us_observe_diag.argtypes = [C.c_uint32] * 10
        maximum = 0xFFFFFFFF
        self.dll.us_observe_diag(1000, 1, 7, 0, maximum, maximum, maximum, maximum, maximum, maximum)
        self.assertTrue(self.dll.us_sending())
        self.dll.us_observe(1001, 20, 15, 0)  # Cannot overwrite live TX.
        self.dll.us_complete()
        raw = self.take()
        self.assertIn(b'"boot_stage":1', raw)
        for field in (b'"frames":4294967295', b'"hello_ok":4294967295',
                      b'"tx_start_ok":4294967295', b'"tx_start_fail":4294967295',
                      b'"tx_done":4294967295', b'"tx_fault":4294967295'):
            self.assertIn(field, raw)
        self.dll.us_observe(1002, 136, 0xFFFFF, 1)  # Publish only after scheduler.
        self.dll.us_poll(1002)
        self.assertFalse(self.dll.us_sending())
        self.now = 1003
        command = self.command()
        self.send(command.packet)
        command.verify_result(self.complete())
        self.assertEqual(self.dll.us_effects(), 10)
        self.assertEqual(self.dll.us_restarts(), 1)

    def test_status_reports_blocked_probe_once_and_never_programs(self):
        self.dll.us_observe(1000, 136, 123, 1)
        self.dll.us_poll(1000)
        self.dll.us_complete()
        self.dll.us_poll(1000)
        self.take()
        self.dll.us_fault(1)
        self.send(self.probe)
        self.dll.us_poll(1499)
        self.assertFalse(self.dll.us_sending())
        self.dll.us_poll(1500)
        self.assertTrue(self.dll.us_sending())
        self.dll.us_complete()
        self.dll.us_poll(1500)
        raw = self.take()
        self.assertIn(b'"reason":1', raw)
        self.assertIn(b'"rx":24', raw)
        self.dll.us_poll(1600)
        self.assertFalse(self.dll.us_sending())
        self.assertEqual(self.dll.us_effects(), 0)
        self.assertEqual(self.dll.us_restarts(), 0)
        self.off.us_observe(1000, 1, 7, 0)
        self.assertEqual(self.off.us_driver_calls(), 0)

    def test_off_and_existing_uart_owner_have_zero_driver_or_storage_effects(self):
        self.off.us_reset(); self.assertFalse(self.off.us_init()); self.off.us_poll(1000)
        self.assertEqual(self.off.us_effects(), 0); self.assertEqual(self.off.us_driver_calls(), 0)
        self.dll.us_reset(); self.dll.us_fault(14); self.assertFalse(self.dll.us_init())
        self.assertEqual(self.dll.us_driver_calls(), 0)
        self.dll.us_reset(); self.dll.us_fault(10); self.assertFalse(self.dll.us_init())
        self.assertEqual(self.dll.us_effects(), 0)


if __name__ == "__main__":
    # Windows PowerShell 5 treats ordinary native stderr as a terminating error
    # under the public host runner's Stop policy. Keep test status on stdout.
    unittest.main(testRunner=unittest.TextTestRunner(stream=sys.stdout, verbosity=2))
