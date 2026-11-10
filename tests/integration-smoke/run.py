#!/usr/bin/env python3
"""Run the compose-backed integration IR MEL smoke test."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import time
import tomllib
from pathlib import Path
from typing import Mapping, Sequence
from urllib.error import URLError
from urllib.parse import urlparse
from urllib.request import urlopen


class SmokeError(RuntimeError):
    """Raised when the smoke test cannot satisfy one required boundary check."""


class Runner:
    """Runs shell commands with captured output and categorized failures."""

    def __init__(self, cwd: Path, env: Mapping[str, str]) -> None:
        self.cwd = cwd
        self.env = dict(os.environ) | dict(env)

    def run(self, command: Sequence[str], *, capture_output: bool = True) -> subprocess.CompletedProcess[str]:
        completed = subprocess.run(
            list(command),
            cwd=self.cwd,
            env=self.env,
            text=True,
            capture_output=capture_output,
            check=False,
        )
        if completed.returncode != 0:
            raise SmokeError(
                f"command failed ({completed.returncode}): {' '.join(command)}\n"
                f"stdout:\n{completed.stdout}\nstderr:\n{completed.stderr}"
            )
        return completed


def http_host(host: str) -> str:
    """Return a connectable host for a service bound to the given address."""

    return "127.0.0.1" if host in {"0.0.0.0", "::"} else host


def resolve_owp_listen(owp_uri: str) -> str:
    """Return the fixture listen address from the runtime OWP URI."""

    parsed = urlparse(owp_uri)
    if parsed.scheme != "ws" or not parsed.hostname or parsed.port is None:
        raise SmokeError("owp_uri must be ws://<host>:<port>[/path]")
    return f"{parsed.hostname}:{parsed.port}"


def smoke_settings(script_dir: Path) -> tuple[dict[str, str], str, str]:
    """Resolve settings from config files to coordinate test fixtures."""

    optical_config = tomllib.loads((script_dir / "config" / "optical.toml").read_text())
    couloir_config = tomllib.loads((script_dir / "config" / "couloir.toml").read_text())
    project_root = script_dir.parents[1]
    runtime_config = json.loads((project_root / "config" / "default.json").read_text())

    optical_health_config = optical_config.get("health")
    if not isinstance(optical_health_config, dict):
        raise SmokeError("Squall optical config must contain a [health] table")
    optical_host = str(optical_health_config.get("address", ""))
    optical_config_port = int(optical_health_config.get("port", 0))
    if not optical_host or optical_config_port <= 0 or optical_config_port > 65535:
        raise SmokeError("Squall optical health config must include address and port")
        
    ctrl_addr = str(couloir_config["tcp_addr"])
    ctrl_host, separator, port_text = ctrl_addr.rpartition(":")
    if not ctrl_host or not separator or not port_text:
        raise SmokeError("couloir tcp_addr must be host:port")
    
    couloir_metrics_port = int(couloir_config["metrics_port"])

    owp_uri = str(runtime_config["owp_uri"])
    resolved_owp = urlparse(owp_uri)
    if resolved_owp.port is None:
        raise SmokeError("owp_uri must include a port")
        
    dis_port = int(optical_config["inputs"]["dis"]["port"])
    dis_multicast_ip = str(optical_config["inputs"]["dis"]["multicast_addr"])
    dis_multicast_iface = str(optical_config["inputs"]["dis"]["multicast_iface"])

    env = {
        "IR_SEARCH_SKILL_OWP_FIXTURE_LISTEN": resolve_owp_listen(owp_uri),
        "IR_SEARCH_SKILL_DIS_PORT": str(dis_port),
        "IR_SEARCH_SKILL_DIS_MULTICAST_IP": dis_multicast_ip,
        "IR_SEARCH_SKILL_DIS_MULTICAST_IFACE": dis_multicast_iface,
    }
    return (
        env,
        f"http://{http_host(optical_host)}:{optical_config_port}/health",
        f"http://{http_host(ctrl_host)}:{couloir_metrics_port}/ready",
    )


def detect_provider() -> tuple[tuple[str, ...], tuple[str, ...]]:
    """Return compose and container runtime commands."""

    if shutil.which("podman-compose") is not None and shutil.which("podman") is not None:
        return ("podman-compose",), ("podman",)
    if shutil.which("podman") is not None:
        probe = subprocess.run(["podman", "compose", "version"], text=True, capture_output=True, check=False)
        if probe.returncode == 0:
            return ("podman", "compose"), ("podman",)
    if shutil.which("docker") is not None:
        probe = subprocess.run(["docker", "compose", "version"], text=True, capture_output=True, check=False)
        if probe.returncode == 0:
            return ("docker", "compose"), ("docker",)
    raise SmokeError("compose provider unavailable: install podman-compose, podman compose, or docker compose")


def require_image(runtime: tuple[str, ...], image: str) -> None:
    """Fail if a required local container image is not staged."""

    if runtime[0] == "podman":
        command = (*runtime, "image", "exists", image)
    else:
        command = (*runtime, "image", "inspect", image)
    completed = subprocess.run(list(command), text=True, capture_output=True, check=False)
    if completed.returncode != 0:
        raise SmokeError(f"artifact staging failure: required local image is missing: {image}")


def require_dev_binary(runtime: tuple[str, ...], image: str, workspace: Path, build_volume: str, binary: str) -> None:
    """Fail if the dev build volume does not contain one expected current-source binary."""

    completed = subprocess.run(
        [
            *runtime,
            "run",
            "--rm",
            "-v",
            f"{workspace}:/workspace:z",
            "-v",
            f"{build_volume}:/workspace/build",
            "-w",
            "/workspace",
            image,
            "test",
            "-x",
            f"/workspace/build/{binary}",
        ],
        text=True,
        capture_output=True,
        check=False,
    )
    if completed.returncode != 0:
        raise SmokeError(
            f"artifact staging failure: dev build output is missing /workspace/build/{binary}; run make dev-build"
        )


def wait_for_file(path: Path, timeout_seconds: float) -> None:
    """Wait until a file exists and contains at least one byte."""

    deadline = time.monotonic() + timeout_seconds
    while time.monotonic() < deadline:
        if path.exists() and path.stat().st_size > 0:
            return
        time.sleep(0.2)
    raise SmokeError(f"OWP assertion failure: timed out waiting for {path}")


def wait_for_http_status(url: str, expected_status: int, timeout_seconds: float, category: str) -> None:
    """Wait until one HTTP endpoint returns the expected status."""

    deadline = time.monotonic() + timeout_seconds
    last_error = "endpoint did not respond"
    while time.monotonic() < deadline:
        try:
            with urlopen(url, timeout=1.0) as response:  # noqa: S310 - local smoke endpoints only
                body = response.read().decode()
                if response.status == expected_status:
                    return
                last_error = f"expected HTTP {expected_status}, got {response.status}: {body}"
        except URLError as error:
            last_error = str(error)
        time.sleep(0.2)
    raise SmokeError(f"{category}: {last_error}")


def pub_payloads(capture_path: Path) -> list[Mapping[str, object]]:
    """Return parsed OWP PUB payloads captured by the fixture."""

    payloads: list[Mapping[str, object]] = []
    if not capture_path.exists():
        return payloads
    for line in capture_path.read_text().splitlines():
        if not line.strip():
            continue
        record = json.loads(line)
        frame = str(record.get("frame", ""))
        if not frame.startswith("PUB "):
            continue
        _op, _space, rest = frame.partition(" ")
        _topic, _space, payload_text = rest.partition(" ")
        if payload_text:
            payload = json.loads(payload_text)
            if isinstance(payload, dict):
                payloads.append(payload)
    return payloads


def wait_for_publications(capture_path: Path, timeout_seconds: float) -> dict[str, int]:
    """Wait for status and observation publications."""

    deadline = time.monotonic() + timeout_seconds
    last_counts = {"ServiceStatus": 0, "ObservationMeasurementReport": 0}
    while time.monotonic() < deadline:
        payloads = pub_payloads(capture_path)
        counts = {
            "ServiceStatus": sum(1 for payload in payloads if "ServiceStatus" in payload),
            "ObservationMeasurementReport": sum(1 for payload in payloads if "ObservationMeasurementReport" in payload),
        }
        if counts["ServiceStatus"] > 0 and counts["ObservationMeasurementReport"] > 0:
            return counts
        last_counts = counts
        time.sleep(0.2)
    raise SmokeError(f"OWP assertion failure: timed out waiting for publications: {last_counts}")


def main() -> int:
    script_dir = Path(__file__).resolve().parent
    project_root = script_dir.parents[1]
    artifacts_dir = Path(os.environ.get("ARTIFACTS_DIR", project_root / "build" / "integration-smoke")).resolve()
    capture_path = artifacts_dir / "owp.jsonl"
    ready_path = artifacts_dir / "owp-ready"
    dis_ready_path = artifacts_dir / "dis-ready"

    squall_library = Path(os.environ.get("IR_MEL_LIBRARY_PATH", "vendor/libs/libir_mel.so"))
    if not squall_library.is_absolute():
        squall_library = project_root / squall_library
    if not squall_library.is_file() or squall_library.stat().st_size == 0:
        print(f"artifact staging failure: missing IR MEL library at {squall_library}", file=sys.stderr)
        return 1

    workspace_dir = Path(os.environ.get("WORKSPACE_DIR", project_root)).resolve()
    build_volume = os.environ.get("BUILD_VOL", "ir-search-and-track-build")

    required_env = [
        "IRST_DEV_IMAGE",
        "SQUALL_OPTICAL_IMAGE",
        "SQUALL_COULOIR_IMAGE",
        "LA_CAL_HARNESS_IMAGE",
    ]
    missing = [name for name in required_env if not os.environ.get(name)]
    if missing:
        print(f"artifact staging failure: missing environment variables: {', '.join(missing)}", file=sys.stderr)
        return 1

    try:
        compose_cmd, runtime_cmd = detect_provider()
        for image_var in required_env:
            require_image(runtime_cmd, os.environ[image_var])
        require_dev_binary(runtime_cmd, os.environ["IRST_DEV_IMAGE"], workspace_dir, build_volume, "ir-search-and-track")
        settings_env, optical_health_url, couloir_ready_url = smoke_settings(script_dir)
    except SmokeError as error:
        print(str(error), file=sys.stderr)
        return 1

    artifacts_dir.mkdir(parents=True, exist_ok=True)
    artifacts_dir.chmod(0o777)
    for path in (capture_path, ready_path, dis_ready_path):
        if path.exists():
            path.unlink()

    env = {
        "ARTIFACTS_DIR": str(artifacts_dir),
        "WORKSPACE_DIR": str(workspace_dir),
        "BUILD_VOL": build_volume,
        "IRST_DEV_IMAGE": os.environ["IRST_DEV_IMAGE"],
        "SQUALL_OPTICAL_IMAGE": os.environ["SQUALL_OPTICAL_IMAGE"],
        "SQUALL_COULOIR_IMAGE": os.environ["SQUALL_COULOIR_IMAGE"],
        "LA_CAL_HARNESS_IMAGE": os.environ["LA_CAL_HARNESS_IMAGE"],
        "IR_MEL_LIBRARY_PATH": str(squall_library),
    } | settings_env
    runner = Runner(script_dir, env)
    project_name = "irst-integration-smoke"
    compose = (*compose_cmd, "-p", project_name, "-f", str(script_dir / "compose.yaml"))

    dis_fixture: subprocess.Popen[str] | None = None
    try:
        dis_fixture = subprocess.Popen(
            [
                sys.executable,
                str(script_dir / "dis_fixture.py"),
                "--multicast-addr",
                env["IR_SEARCH_SKILL_DIS_MULTICAST_IP"],
                "--port",
                env["IR_SEARCH_SKILL_DIS_PORT"],
                "--interface",
                env["IR_SEARCH_SKILL_DIS_MULTICAST_IFACE"],
                "--ready-file",
                str(dis_ready_path),
            ],
            cwd=script_dir,
            text=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        wait_for_file(dis_ready_path, 5.0)

        runner.run((*compose, "up", "-d", "owp-fixture", "squall-optical"))
        wait_for_file(ready_path, 20.0)
        wait_for_http_status(optical_health_url, 200, 30.0, "Optical reachability failure")

        runner.run((*compose, "up", "-d", "couloir"))
        wait_for_http_status(couloir_ready_url, 200, 30.0, "Couloir reachability failure")

        runner.run((*compose, "up", "-d", "ir-search-and-track"))
        counts = wait_for_publications(capture_path, 60.0)
        print(json.dumps({"capture": str(capture_path), "publications": counts}, indent=2, sort_keys=True))
        return 0
    except SmokeError as error:
        print(str(error), file=sys.stderr)
        print("\n--- compose logs ---", file=sys.stderr)
        try:
            print(runner.run((*compose, "logs")).stdout, file=sys.stderr)
        except SmokeError as log_error:
            print(str(log_error), file=sys.stderr)
        return 1
    finally:
        if dis_fixture is not None and dis_fixture.poll() is None:
            dis_fixture.terminate()
            try:
                dis_fixture.wait(timeout=5.0)
            except subprocess.TimeoutExpired:
                dis_fixture.kill()
                dis_fixture.wait(timeout=5.0)
        subprocess.run(list((*compose, "down", "--remove-orphans", "-t", "5")), cwd=script_dir, env=runner.env, check=False)


if __name__ == "__main__":
    raise SystemExit(main())
