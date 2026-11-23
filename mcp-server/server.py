# SPDX-License-Identifier: AGPL-3.0-only
from typing import Any

from mcp.server.fastmcp import FastMCP

import ipc_client

server = FastMCP("SoundFont MCP")


def _request(instance_id: str, method: str, **arguments) -> dict[str, Any]:
    try:
        return ipc_client.request(instance_id, method, **arguments)
    except ipc_client.PipeError as exc:
        return {"success": False, "error": str(exc)}


@server.tool()
def list_instances() -> dict[str, list[dict[str, Any]]]:
    """List the currently available SoundFont MCP plug-in instances in local DAWs."""
    return {"instances": ipc_client.list_instances()}


@server.tool()
def get_current_state(instance_id: str) -> dict[str, Any]:
    """Read the SoundFont, preset, and asynchronous loading status of an instance."""
    return _request(instance_id, "get_current_state")


@server.tool()
def get_presets(instance_id: str) -> dict[str, Any]:
    """List the presets in the instance's SoundFont, including zero-based bank and program."""
    return _request(instance_id, "get_presets")


@server.tool()
def select_preset(instance_id: str, bank: int, program: int) -> dict[str, Any]:
    """Select a preset by bank and program. Check preset_applied; an idle DAW may defer it."""
    return _request(instance_id, "select_preset", bank=bank, program=program)


@server.tool()
def load_soundfont(instance_id: str, file_path: str) -> dict[str, Any]:
    """Queue an SF2 or SF3 load from a local path. Poll get_current_state for the result."""
    return _request(instance_id, "load_soundfont", file_path=file_path)


if __name__ == "__main__":
    server.run(transport="stdio")
