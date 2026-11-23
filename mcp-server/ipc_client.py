# SPDX-License-Identifier: AGPL-3.0-only
import json
import os
import re

import pywintypes
import win32con
import win32event
import win32file
import win32pipe
import win32security

PIPE_DIRECTORY = "\\\\.\\pipe\\"
PIPE_PREFIX = "SoundFontMCP.v1."
INSTANCE_ID = re.compile(r"[0-9a-f]{32}")
MAX_REQUEST_BYTES = 32768
MAX_REPLY_BYTES = 8 * 1024 * 1024
TIMEOUT_MS = 2500


class PipeError(Exception):
    """The requested plug-in instance did not return a valid response."""


def _operation(handle, start):
    event = win32event.CreateEvent(None, True, False, None)
    overlapped = pywintypes.OVERLAPPED()
    overlapped.hEvent = event
    try:
        status, buffer = start(overlapped)
        if status == 997:  # ERROR_IO_PENDING
            if win32event.WaitForSingleObject(event, TIMEOUT_MS) != win32event.WAIT_OBJECT_0:
                # Each request uses its own handle and issues one operation at a time.
                win32file.CancelIo(handle)
                try:
                    win32file.GetOverlappedResult(handle, overlapped, True)
                except pywintypes.error:
                    pass
                raise PipeError("Pipe request timed out.")
        elif status != 0:
            raise PipeError(f"Windows pipe I/O failed with status {status}.")
        count = win32file.GetOverlappedResult(handle, overlapped, True)
        return buffer, count
    finally:
        event.Close()


def request(instance_id: str, method: str, **arguments) -> dict:
    if not INSTANCE_ID.fullmatch(instance_id):
        raise PipeError("Invalid SoundFont MCP instance ID.")
    name = PIPE_DIRECTORY + PIPE_PREFIX + instance_id
    payload = json.dumps({"instance_id": instance_id, "method": method, **arguments}).encode("utf-8")
    if len(payload) > MAX_REQUEST_BYTES:
        raise PipeError("Request exceeds the pipe size limit.")
    try:
        try:
            win32pipe.WaitNamedPipe(name, TIMEOUT_MS)
        except pywintypes.error as exc:
            raise PipeError("Instance unavailable or busy. Refresh list_instances.") from exc
        handle = win32file.CreateFile(
            name, win32con.GENERIC_READ | win32con.GENERIC_WRITE, 0, None,
            win32con.OPEN_EXISTING,
            win32con.FILE_FLAG_OVERLAPPED | win32con.SECURITY_SQOS_PRESENT
            | (win32security.SecurityIdentification << 16),
            None,
        )
        try:
            win32pipe.SetNamedPipeHandleState(handle, win32pipe.PIPE_READMODE_MESSAGE, None, None)
            _, written = _operation(handle, lambda io: win32file.WriteFile(handle, payload, io))
            if written != len(payload):
                raise PipeError("Incomplete pipe request.")
            data, count = _operation(handle, lambda io: win32file.ReadFile(handle, MAX_REPLY_BYTES, io))
        finally:
            handle.Close()
        reply = json.loads(bytes(data[:count]))
        if not isinstance(reply, dict) or not (
            reply.get("instance_id") == instance_id
            or reply.get("success") is False
        ):
            raise PipeError("Pipe response has an invalid instance ID.")
        return reply
    except (pywintypes.error, ValueError, TypeError) as exc:
        raise PipeError("Could not communicate with the SoundFont MCP instance.") from exc


def list_instances() -> list[dict]:
    instances = []
    for name in sorted(os.listdir(PIPE_DIRECTORY)):
        candidate = name.removeprefix(PIPE_PREFIX)
        if candidate == name or not INSTANCE_ID.fullmatch(candidate):
            continue
        try:
            state = request(candidate, "get_current_state")
            if state.get("instance_id") == candidate:
                instances.append(state)
        except PipeError:
            # A DAW can close an instance between enumeration and the request.
            continue
    return instances
