# SPDX-License-Identifier: AGPL-3.0-only
import time
from pathlib import Path

from typing import Annotated, Any, Literal

from pydantic import Field

from mcp.server.fastmcp import FastMCP

import ipc_client

server = FastMCP("SF2Palette MCP Server", instructions=(
    "Use these tools when a DAW such as REAPER contains SF2Palette and the user wants to "
    "load a .sf2/.sf3 file or choose a preset. Discover the instance with list_instances, "
    "in REAPER use the following Lua helper on the target online track FX. "
    f"local resolve = dofile([[{Path(__file__).resolve().with_name('reaper_instance_id.lua').as_posix()}]]); "
    "return assert(resolve(track, fxIndex)). Track and FX indexes in ReaScript are zero-based. "
    "If several SF2Palette FX are on the target track, identify the intended slot or ask. "
    "Call load_soundfont with the resolved ID and the absolute SoundFont path. "
    "Use the returned file_path and preset to verify the result without inspecting the GUI. "
    "Never infer a track from list order, preset, or track name alone. If live FX identification is unavailable, use Copy ID."
))


def _request(instance_id: str, method: str, **arguments) -> dict[str, Any]:
    try:
        return ipc_client.request(instance_id, method, **arguments)
    except ipc_client.PipeError as exc:
        return {"success": False, "error": str(exc)}


@server.tool()
def list_instances() -> dict[str, list[dict[str, Any]]]:
    """Find SF2Palette instances in REAPER or other local DAWs. Match the live target FX sf2paletteInstanceId or Copy ID. Track names are informational."""
    return {"instances": ipc_client.list_instances()}


@server.tool()
def get_current_state(instance_id: str) -> dict[str, Any]:
    """Read the selection_id, loading status, and saved and effective (host-adjusted) performance settings."""
    return _request(instance_id, "get_current_state")


@server.tool()
def get_presets(instance_id: str, query: str | None = None,
                bank: Annotated[int, Field(ge=0, le=65535)] | None = None,
                drum_kit: bool | None = None) -> dict[str, Any]:
    """List presets, optionally filtering by case-insensitive name substring, zero-based bank, and drum kit flag."""
    filters = {"query": query, "bank": bank, "drum_kit": drum_kit}
    return _request(instance_id, "get_presets", **{k: v for k, v in filters.items() if v is not None})


@server.tool()
def select_preset(instance_id: str, bank: int, program: int) -> dict[str, Any]:
    """Select a preset by bank and program. Check preset_applied; an idle DAW may defer it."""
    return _request(instance_id, "select_preset", bank=bank, program=program)


@server.tool()
def load_soundfont(instance_id: str, file_path: str, wait: bool = True,
                   timeout_seconds: Annotated[float, Field(ge=0, le=30)] = 5.0) -> dict[str, Any]:
    """Open a .sf2/.sf3 by absolute local path in the selected SF2Palette DAW instance.
    By default wait for the loaded file_path and preset. On timeout or wait=False, poll
    get_current_state and match load_id. Never retry a load just because it is still loading.
    """
    queued = _request(instance_id, "load_soundfont", file_path=file_path)
    if not queued.get("accepted") or not wait or "load_id" not in queued:
        return queued
    deadline = time.monotonic() + timeout_seconds
    while time.monotonic() < deadline:
        state = _request(instance_id, "get_current_state")
        if state.get("success") is False:
            return {**queued, "status_error": state["error"]}
        if state.get("load_id") != queued["load_id"]:
            return {**queued, "success": False, "load_status": "superseded",
                    "error": "Another load replaced this request."}
        if not state["loading"]:
            success = not state["error"] and bool(state["file_path"])
            return {**state, "accepted": True, "success": success,
                    "load_status": "ready" if success else "failed"}
        time.sleep(min(0.1, max(0, deadline - time.monotonic())))
    return queued


Offset = Annotated[int, Field(ge=-100, le=100)]


@server.tool()
def set_performance_settings(
    instance_id: str, selection_id: str,
    auto_feel: Annotated[int, Field(ge=0, le=100)] | None = None,
    brightness: Offset | None = None, release: Offset | None = None,
    volume_db: Annotated[int, Field(ge=-24, le=12)] | None = None,
    attack: Offset | None = None, decay: Offset | None = None, sustain: Offset | None = None,
    profile: Literal["auto", "none", "piano", "strings", "winds", "guitar", "synth_lead"] | None = None,
) -> dict[str, Any]:
    """Update specified settings using selection_id from get_current_state or select_preset.
    Auto feel strength is instance-wide. Other settings are remembered per preset.
    Percent offsets use 0 for neutral. Playback automation takes precedence over saved values.
    """
    values = dict(auto_feel=auto_feel, brightness=brightness, release=release, volume_db=volume_db,
                  attack=attack, decay=decay, sustain=sustain, profile=profile)
    return _request(instance_id, "set_performance_settings", selection_id=selection_id,
                    **{k: v for k, v in values.items() if v is not None})


@server.tool()
def audition_preset(instance_id: str, selection_id: str) -> dict[str, Any]:
    """Queue one audition of the selected preset without changing Auto Audition.
    Use selection_id from get_current_state or select_preset. Playback requires an active audio callback.
    """
    return _request(instance_id, "audition_preset", selection_id=selection_id)


if __name__ == "__main__":
    server.run(transport="stdio")
