# SPDX-License-Identifier: AGPL-3.0-only
from typing import Annotated, Any, Literal

from pydantic import Field

from mcp.server.fastmcp import FastMCP

import ipc_client

server = FastMCP("SF2Palette MCP Server")


def _request(instance_id: str, method: str, **arguments) -> dict[str, Any]:
    try:
        return ipc_client.request(instance_id, method, **arguments)
    except ipc_client.PipeError as exc:
        return {"success": False, "error": str(exc)}


@server.tool()
def list_instances() -> dict[str, list[dict[str, Any]]]:
    """List the currently available SF2Palette plug-in instances in local DAWs."""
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
def load_soundfont(instance_id: str, file_path: str) -> dict[str, Any]:
    """Queue an SF2 or SF3 load from a local path. Poll get_current_state for the result."""
    return _request(instance_id, "load_soundfont", file_path=file_path)


Offset = Annotated[int, Field(ge=-100, le=100)]


@server.tool()
def set_performance_settings(
    instance_id: str, selection_id: str,
    auto_feel: Annotated[int, Field(ge=0, le=100)] | None = None,
    brightness: Offset | None = None, release: Offset | None = None,
    volume_db: Annotated[int, Field(ge=-24, le=12)] | None = None,
    attack: Offset | None = None, decay: Offset | None = None, sustain: Offset | None = None,
    profile: Literal["auto", "none", "piano", "strings", "winds", "guitar"] | None = None,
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
