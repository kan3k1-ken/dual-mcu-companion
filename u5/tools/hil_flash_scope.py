#!/usr/bin/env python3
"""Fail-closed validation for the U5 public flash/HIL runner."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import struct
import subprocess
import sys
import time
from pathlib import Path
from typing import Any

import yaml


PAGE_SIZE = 0x2000
FLASH_START = 0x08000000
FLASH_END = 0x08200000
PROTECTED_TAIL_START = 0x081D0000
BOOTLOADER_END = 0x08020000
PRIMARY_END = 0x080F0000
EXPECTED_ARTIFACT = "u5/target/artifacts/build/target.elf"
EXPECTED_PLAN = ".agentic-hil/u5/testconfig.yaml"
EXPECTED_TARGET = {
    "configTargetName": "stm32u575-u5-board",
    "boardId": "u5-board",
    "mcu": "STM32U575",
    "transport": "stlink-v3minie-through-fs-link-j3",
    "artifactPath": EXPECTED_ARTIFACT,
    "reactorPlan": EXPECTED_PLAN,
}
class GuardError(ValueError):
    pass


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def parse_number(value: Any, label: str) -> int:
    if isinstance(value, bool):
        raise GuardError(f"{label} must be an integer address")
    if isinstance(value, int):
        number = value
    elif isinstance(value, str):
        try:
            number = int(value, 0)
        except ValueError as exc:
            raise GuardError(f"{label} is not an integer address: {value!r}") from exc
    else:
        raise GuardError(f"{label} must be an integer address")
    if number < 0 or number > 0x100000000:
        raise GuardError(f"{label} is outside the 32-bit address space")
    return number


def merge_ranges(ranges: list[tuple[int, int]]) -> list[tuple[int, int]]:
    ordered = sorted(ranges)
    merged: list[tuple[int, int]] = []
    for start, end in ordered:
        if start < 0 or end <= start or end > 0x100000000:
            raise GuardError(f"Invalid half-open address range [{start:#x}, {end:#x})")
        if merged and start <= merged[-1][1]:
            merged[-1] = (merged[-1][0], max(merged[-1][1], end))
        else:
            merged.append((start, end))
    return merged


def parse_ranges(value: Any, label: str, *, page_aligned: bool = False) -> list[tuple[int, int]]:
    if not isinstance(value, list) or not value:
        raise GuardError(f"flashScope.{label} must be a non-empty range list")
    ranges: list[tuple[int, int]] = []
    for index, item in enumerate(value):
        if not isinstance(item, dict) or set(item) != {"start", "endExclusive"}:
            raise GuardError(f"flashScope.{label}[{index}] must contain only start and endExclusive")
        start = parse_number(item["start"], f"flashScope.{label}[{index}].start")
        end = parse_number(item["endExclusive"], f"flashScope.{label}[{index}].endExclusive")
        if page_aligned and (start % PAGE_SIZE or end % PAGE_SIZE):
            raise GuardError(f"flashScope.{label}[{index}] must align to 8 KiB erase pages")
        ranges.append((start, end))
    return merge_ranges(ranges)


def parse_elf_load_ranges(path: Path) -> tuple[list[tuple[int, int]], list[tuple[int, int]]]:
    data = path.read_bytes()
    if len(data) < 52 or data[:4] != b"\x7fELF":
        raise GuardError("Artifact is not a complete ELF32 image")
    ident = data[4:16]
    if ident[0] != 1 or ident[1] != 1 or ident[2] != 1:
        raise GuardError("Only ELF32 little-endian version-1 images are accepted")
    elf_type, machine, version = struct.unpack_from("<HHI", data, 16)
    if elf_type != 2 or machine != 40 or version != 1:
        raise GuardError("ELF must be an ARM ELF32 executable")
    header_size = struct.unpack_from("<H", data, 40)[0]
    phoff = struct.unpack_from("<I", data, 28)[0]
    phentsize, phnum = struct.unpack_from("<HH", data, 42)
    if header_size < 52 or phentsize < 32 or phnum == 0:
        raise GuardError("ELF program-header table is missing or malformed")
    table_end = phoff + phentsize * phnum
    if phoff < header_size or table_end > len(data) or table_end > 0x100000000:
        raise GuardError("ELF program-header table exceeds the artifact")

    program_ranges: list[tuple[int, int]] = []
    erase_ranges: list[tuple[int, int]] = []
    for index in range(phnum):
        offset = phoff + index * phentsize
        kind, file_offset, _vaddr, paddr, filesz, memsz, _flags, _align = struct.unpack_from(
            "<IIIIIIII", data, offset
        )
        if kind != 1 or filesz == 0:
            continue
        if filesz > memsz or file_offset + filesz > len(data):
            raise GuardError(f"ELF PT_LOAD[{index}] has invalid file/memory bounds")
        end = paddr + filesz
        if paddr < FLASH_START or end <= paddr or end > FLASH_END or end > 0x100000000:
            raise GuardError(f"ELF PT_LOAD[{index}] writes outside U5 non-secure Flash")
        if paddr + memsz > 0x100000000:
            raise GuardError(f"ELF PT_LOAD[{index}] memory range overflows 32-bit addresses")
        program_ranges.append((paddr, end))
        erase_ranges.append((paddr // PAGE_SIZE * PAGE_SIZE, (end + PAGE_SIZE - 1) // PAGE_SIZE * PAGE_SIZE))

    if not program_ranges:
        raise GuardError("ELF contains no file-backed PT_LOAD data for Flash")
    return merge_ranges(program_ranges), merge_ranges(erase_ranges)


def validate_flash_scope(
    task: dict[str, Any],
    program_ranges: list[tuple[int, int]],
    erase_ranges: list[tuple[int, int]],
) -> dict[str, Any]:
    scope = task.get("flashScope")
    if not isinstance(scope, dict):
        raise GuardError("Active task has no exact flashScope declaration")
    allowed_keys = {"programRanges", "eraseRanges", "maintenanceClass"}
    if set(scope) != allowed_keys:
        raise GuardError("flashScope must declare exact programRanges, eraseRanges and maintenanceClass")
    expected_program = parse_ranges(scope["programRanges"], "programRanges")
    expected_erase = parse_ranges(scope["eraseRanges"], "eraseRanges", page_aligned=True)
    if expected_program != program_ranges:
        raise GuardError("ELF PT_LOAD program spans do not exactly match task flashScope.programRanges")
    if expected_erase != erase_ranges:
        raise GuardError("8 KiB page erase spans do not exactly match task flashScope.eraseRanges")

    for start, end in program_ranges + erase_ranges:
        if start < FLASH_START or end > FLASH_END:
            raise GuardError("Declared flash scope exceeds U5 Flash")
        if start < FLASH_END and end > PROTECTED_TAIL_START:
            raise GuardError("Generic U5 HIL may not program or erase the persistent/configuration tail")

    touches_bootloader = any(start < BOOTLOADER_END and end > FLASH_START for start, end in program_ranges + erase_ranges)
    maintenance_class = scope["maintenanceClass"]
    if maintenance_class == "bootloader-recovery":
        if not touches_bootloader:
            raise GuardError("bootloader-recovery scope must actually overlap the Bootloader")
        if any(end > PRIMARY_END for start, end in program_ranges + erase_ranges):
            raise GuardError("Generic bootloader recovery may cover Bootloader and Primary only")
    elif maintenance_class in {"application", "primary-recovery"}:
        if touches_bootloader:
            raise GuardError("Bootloader writes require explicit bootloader-recovery maintenance scope")
        if any(start < BOOTLOADER_END or end > PRIMARY_END for start, end in program_ranges + erase_ranges):
            raise GuardError("Generic application HIL is restricted to the Primary image region")
    else:
        raise GuardError("Non-bootloader scope must use application or primary-recovery maintenanceClass")
    return {
        "programRanges": [{"start": f"0x{s:08X}", "endExclusive": f"0x{e:08X}"} for s, e in program_ranges],
        "eraseRanges": [{"start": f"0x{s:08X}", "endExclusive": f"0x{e:08X}"} for s, e in erase_ranges],
        "maintenanceClass": maintenance_class,
    }


def _norm_repo_path(value: str) -> str:
    if not isinstance(value, str):
        raise GuardError("Repository paths must be strings")
    normalized = value.replace("\\", "/")
    if not normalized or any(part in {"", ".", ".."} for part in normalized.split("/")):
        raise GuardError(f"Repository path is not canonical: {value!r}")
    return normalized.lower()


def validate_authority(task_id: str, governance: dict[str, Any], task: dict[str, Any], *, require_hardware: bool) -> None:
    task_ref = governance.get("task")
    expected_ref = f"tasks/{task_id}.json"
    if task_ref != expected_ref:
        raise GuardError("U5 lane governance does not point at EMBEDDED_TASK_ID")
    if task.get("taskId") != task_id:
        raise GuardError("Active task package identity does not match EMBEDDED_TASK_ID")
    if task.get("profile") != "u5-firmware":
        raise GuardError("Active task is not routed through the U5 firmware profile")
    if task.get("status") not in {"in-progress", "verification-pending"}:
        raise GuardError("Active task is not in an HIL-eligible lifecycle state")
    hold = task.get("validationHold")
    if isinstance(hold, dict) and hold.get("active") is True:
        raise GuardError("Active task has a validation hold")
    permissions = task.get("permissions")
    if not isinstance(permissions, dict) or permissions.get("cli") is not True:
        raise GuardError("Active task does not explicitly authorize CLI execution")
    if require_hardware:
        for name in ("hardware", "flash", "reset"):
            if permissions.get(name) is not True:
                raise GuardError(f"Active task does not explicitly authorize {name}")


def validate_reactor_plan(path: Path, task_artifact: str) -> None:
    plan = yaml.safe_load(path.read_text(encoding="utf-8"))
    if not isinstance(plan, dict) or set(plan) != {"version", "name", "steps"}:
        raise GuardError("Canonical U5 reactor plan has unknown or missing top-level fields")
    if plan["version"] != 1 or plan["name"] != "u5-v1-board-closure" or not isinstance(plan["steps"], list):
        raise GuardError("Canonical U5 reactor plan identity is invalid")
    steps = plan["steps"]
    if len(steps) != 3:
        raise GuardError("U5 reactor plan must contain exactly uart_open, flash, uart_close")
    expected = [
        {"device": "dut", "action": "uart_open", "clear_buffer": True},
        {"device": "dut", "action": "flash", "image_path": task_artifact, "reset_after_flash": True},
        {"device": "dut", "action": "uart_close"},
    ]
    if steps != expected:
        raise GuardError("U5 reactor plan contains an unapproved action or does not flash the bound artifact")


def validate_hil_manifest(manifest: dict[str, Any]) -> dict[str, Any]:
    if manifest.get("authority") != "agentic-hil" or manifest.get("requiresUserAuthorization") is not True:
        raise GuardError("Canonical HIL manifest does not require Agentic HIL user authority")
    target = manifest.get("targets", {}).get("u5")
    if target != EXPECTED_TARGET:
        raise GuardError("Canonical U5 HIL profile does not match its fixed board/artifact contract")
    return target


def validate_lane(lane: dict[str, Any]) -> None:
    public = lane.get("publicEntrypoints")
    if lane.get("lane") != "u5" or lane.get("sourceRoot") != "u5" or not isinstance(public, dict) or public.get("hil") != "u5/tools/Invoke-Hil.ps1":
        raise GuardError("U5 lane manifest does not name its canonical public HIL runner")


def validate_external_config(path: Path, root: Path, task_artifact: str) -> None:
    config = yaml.safe_load(path.read_text(encoding="utf-8"))
    if not isinstance(config, dict):
        raise GuardError("Selected Agentic HIL config is not a YAML mapping")
    workspace = config.get("workspace_root")
    target = config.get("target")
    controller = config.get("debugger")
    device = config.get("devices", {}).get("dut")
    debugger = config.get("debuggers", {}).get("flash-stlink")
    permissions = config.get("permissions")
    artifacts = config.get("artifacts")
    if not isinstance(workspace, str) or os.path.normcase(os.path.abspath(workspace)) != os.path.normcase(str(root.resolve())):
        raise GuardError("Selected Agentic HIL config is bound to another workspace")
    if not isinstance(target, dict) or target.get("name") != "stm32u575-u5-board" or target.get("controller") != EXPECTED_TARGET["transport"]:
        raise GuardError("Selected Agentic HIL config is not the canonical U5 target")
    if not isinstance(debugger, dict) or debugger.get("type") != "stlink" or debugger.get("target_type") != "STM32U575RITx":
        raise GuardError("Selected Agentic HIL config debugger identity is not the expected U5 ST-Link")
    if not isinstance(controller, dict) or not isinstance(device, dict) or device != {"debugger": "flash-stlink", "uart": "telemetry"}:
        raise GuardError("Selected Agentic HIL config does not bind dut to the canonical ST-Link and telemetry UART")
    if (
        debugger.get("probe_id") != controller.get("probe_id")
        or debugger.get("resource_id") != controller.get("resource_id")
        or debugger.get("target_type") != controller.get("target_type")
    ):
        raise GuardError("Selected Agentic HIL config has inconsistent probe identity")
    expected_true = {"allow_probe", "allow_flash", "allow_reset", "allow_com_read"}
    if not isinstance(permissions, dict) or set(permissions) != {
        "allow_probe", "allow_flash", "allow_reset", "allow_com_read", "allow_com_write",
        "allow_can_read", "allow_can_write", "allow_adapter_read", "allow_adapter_write",
        "allow_raw_debugger_commands", "allow_mass_erase",
    }:
        raise GuardError("Selected Agentic HIL config has an unknown or incomplete permission set")
    for name, value in permissions.items():
        if type(value) is not bool or (value is True) != (name in expected_true):
            raise GuardError(f"Selected Agentic HIL config has an unsafe permission: {name}={value!r}")
    if not isinstance(artifacts, dict) or artifacts.get("allow_upload") is not False:
        raise GuardError("Selected Agentic HIL config must keep artifact upload disabled")
    telemetry = config.get("com_ports", {}).get("telemetry")
    if not isinstance(telemetry, dict) or telemetry.get("device") != "COM24" or telemetry.get("resource_id") != "u5-uart-com20" or telemetry.get("baudrate") != 115200:
        raise GuardError("Selected Agentic HIL config telemetry UART differs from the approved U5 lane")
    allowed_roots = artifacts.get("allowed_roots")
    expected_root = _norm_repo_path(str(Path(task_artifact).parent))
    if not isinstance(allowed_roots, list) or expected_root not in {_norm_repo_path(item) for item in allowed_roots}:
        raise GuardError("Selected Agentic HIL config does not include the bound build artifact root")


def validate_task_and_artifact(root: Path, task_id: str, *, require_hardware: bool) -> dict[str, Any]:
    task_path = root / ".codex" / "workspaces" / "u5" / "tasks" / f"{task_id}.json"
    governance_path = root / ".codex" / "workspaces" / "u5" / "governance.json"
    lane_path = root / ".codex" / "workspaces" / "u5" / "lane.json"
    hil_manifest_path = root / ".codex" / "hil-targets.json"
    for path in (task_path, governance_path, lane_path, hil_manifest_path):
        if not path.is_file():
            raise GuardError(f"Required U5 HIL authority input is missing: {path}")
    task = json.loads(task_path.read_text(encoding="utf-8-sig"))
    governance = json.loads(governance_path.read_text(encoding="utf-8-sig"))
    lane = json.loads(lane_path.read_text(encoding="utf-8-sig"))
    manifest = json.loads(hil_manifest_path.read_text(encoding="utf-8-sig"))
    validate_authority(task_id, governance, task, require_hardware=require_hardware)
    validate_lane(lane)
    profile = validate_hil_manifest(manifest)

    completed = subprocess.run(
        ["git", "-C", str(root / "u5"), "status", "--porcelain", "--untracked-files=all"],
        check=True, capture_output=True, text=True,
    ).stdout
    if completed.strip():
        raise GuardError("Refusing U5 HIL from a dirty board-local worktree")
    commit = subprocess.run(
        ["git", "-C", str(root / "u5"), "rev-parse", "HEAD"],
        check=True, capture_output=True, text=True,
    ).stdout.strip().lower()
    binding = task.get("sourceBinding")
    if not isinstance(binding, dict) or binding.get("commit", "").lower() != commit:
        raise GuardError("Active task sourceBinding commit does not match clean U5 HEAD")
    artifact = _norm_repo_path(str(binding.get("artifact", "")))
    if artifact != _norm_repo_path(EXPECTED_ARTIFACT) or artifact != _norm_repo_path(profile["artifactPath"]):
        raise GuardError("Active task artifact binding differs from the canonical U5 HIL artifact")
    artifact_path = root / Path(*EXPECTED_ARTIFACT.split("/"))
    if not artifact_path.is_file():
        raise GuardError("Bound U5 ELF artifact is missing")
    actual_sha = sha256_file(artifact_path)
    expected_sha = str(binding.get("elfSha256", "")).lower()
    if len(expected_sha) != 64 or actual_sha != expected_sha:
        raise GuardError("Bound U5 ELF SHA-256 does not match the active task")
    program_ranges, erase_ranges = parse_elf_load_ranges(artifact_path)
    flash_scope = validate_flash_scope(task, program_ranges, erase_ranges)
    return {
        "taskId": task_id,
        "commit": commit,
        "artifact": EXPECTED_ARTIFACT,
        "artifactSha256": actual_sha,
        "flashScope": flash_scope,
        "artifactAbsolutePath": str(artifact_path.resolve()),
    }


def report_snapshot(path: Path) -> dict[str, Any]:
    if not path.is_file():
        return {"sha256": None, "mtimeNs": None}
    stat = path.stat()
    return {"sha256": sha256_file(path), "mtimeNs": stat.st_mtime_ns}


def validate_report(
    report_path: Path,
    *,
    before_sha256: str | None,
    before_mtime_ns: int | None,
    started_mtime_ns: int,
    artifact: str,
    artifact_sha256: str,
) -> dict[str, Any]:
    if not report_path.is_file():
        raise GuardError("Agentic HIL reactor did not produce its canonical U5 report")
    after = report_snapshot(report_path)
    if after["mtimeNs"] <= started_mtime_ns:
        raise GuardError("Agentic HIL report predates this invocation")
    if before_sha256 is not None and after["sha256"] == before_sha256:
        raise GuardError("Agentic HIL report is unchanged from before this invocation")
    if before_mtime_ns is not None and after["mtimeNs"] <= before_mtime_ns:
        raise GuardError("Agentic HIL report timestamp is not newer than this invocation")
    report = json.loads(report_path.read_text(encoding="utf-8-sig"))
    if report.get("ok") is not True or report.get("audit_ok") is not True:
        raise GuardError("Fresh Agentic HIL report did not pass its top-level result and audit")
    if report.get("cleanup_ok") is not True or report.get("cleanup_errors") != []:
        raise GuardError("Fresh Agentic HIL report did not pass safe cleanup")
    steps = report.get("steps")
    if not isinstance(steps, list) or len(steps) != 3:
        raise GuardError("Fresh Agentic HIL report does not contain exactly three canonical actions")
    expected_actions = ["uart_open", "flash", "uart_close"]
    results: list[dict[str, Any]] = []
    for index, (step, expected_action) in enumerate(zip(steps, expected_actions), start=1):
        if step.get("index") != index or step.get("device") != "dut" or step.get("action") != expected_action:
            raise GuardError("Fresh Agentic HIL report contains an unexpected action sequence")
        result = step.get("result")
        if not isinstance(result, dict) or result.get("ok") is not True or result.get("audit_ok") is not True:
            raise GuardError(f"Agentic HIL action {expected_action} did not pass")
        if result.get("cleanup_required") is not False or result.get("quarantined") is not False:
            raise GuardError(f"Agentic HIL action {expected_action} left unsafe cleanup/quarantine state")
        results.append(result)
    flash = results[1]
    image = flash.get("artifact")
    if (
        flash.get("tool") != "flash_firmware"
        or flash.get("success_confirmed") is not True
        or flash.get("verify") is not True
        or flash.get("reset_after_flash") is not True
        or not isinstance(image, dict)
        or _norm_repo_path(str(image.get("path", ""))) != _norm_repo_path(artifact)
        or str(image.get("sha256", "")).lower() != artifact_sha256
        or flash.get("lease_state") != "released"
        or flash.get("safe_state_confirmed") is not True
        or flash.get("processes_reaped") is not True
        or flash.get("quarantine_id") is not None
    ):
        raise GuardError("Fresh flash report does not prove exact artifact, verify/reset, and safe release")
    close = results[2]
    if close.get("lease_state") != "released" or close.get("safe_state_confirmed") is not True or close.get("processes_reaped") is not True:
        raise GuardError("U5 telemetry UART was not safely closed")
    return {
        "reportPath": str(report_path),
        "reportSha256": after["sha256"],
        "reportMtimeNs": after["mtimeNs"],
        "verified": True,
    }


def load_yaml_mapping(path: Path) -> dict[str, Any]:
    value = yaml.safe_load(path.read_text(encoding="utf-8"))
    if not isinstance(value, dict):
        raise GuardError(f"Expected YAML mapping: {path}")
    return value


def run_guard(args: argparse.Namespace) -> dict[str, Any]:
    root = Path(args.root).resolve()
    task_id = args.task_id
    if not task_id or len(task_id) > 64 or not task_id[0].isalnum() or any(
        char not in "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-" for char in task_id
    ):
        raise GuardError("EMBEDDED_TASK_ID is required and must be a safe U5 task id")
    binding = validate_task_and_artifact(root, task_id, require_hardware=not args.preflight_only)
    plan_path = root / Path(*EXPECTED_PLAN.split("/"))
    if args.reactor_plan.resolve() != plan_path.resolve():
        raise GuardError("HIL runner was given a non-canonical U5 reactor plan")
    validate_reactor_plan(plan_path, binding["artifact"])
    validate_external_config(args.external_config.resolve(), root, binding["artifact"])
    report_path = root / ".agentic-hil" / "reports" / "u5" / "last-report.json"
    binding["externalConfig"] = str(args.external_config.resolve())
    binding["externalConfigSha256"] = sha256_file(args.external_config)
    binding["reportStartedMtimeNs"] = time.time_ns()
    binding["reportBefore"] = report_snapshot(report_path)
    binding["preflightOnly"] = args.preflight_only
    return binding


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    subparsers = parser.add_subparsers(dest="command", required=True)
    guard = subparsers.add_parser("guard")
    guard.add_argument("--root", required=True, type=Path)
    guard.add_argument("--task-id", required=True)
    guard.add_argument("--reactor-plan", required=True, type=Path)
    guard.add_argument("--external-config", required=True, type=Path)
    guard.add_argument("--preflight-only", action="store_true")
    report = subparsers.add_parser("validate-report")
    report.add_argument("--report", required=True, type=Path)
    report.add_argument("--before-sha256")
    report.add_argument("--before-mtime-ns", type=int)
    report.add_argument("--started-mtime-ns", required=True, type=int)
    report.add_argument("--artifact", required=True)
    report.add_argument("--artifact-sha256", required=True)
    args = parser.parse_args(argv)
    try:
        if args.command == "guard":
            result = run_guard(args)
        else:
            result = validate_report(
                args.report,
                before_sha256=args.before_sha256,
                before_mtime_ns=args.before_mtime_ns,
                started_mtime_ns=args.started_mtime_ns,
                artifact=args.artifact,
                artifact_sha256=args.artifact_sha256,
            )
        print(json.dumps(result, separators=(",", ":")))
        return 0
    except Exception as exc:
        print(f"U5 HIL flash-scope guard rejected the operation: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
