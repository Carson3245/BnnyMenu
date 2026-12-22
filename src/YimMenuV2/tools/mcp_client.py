#!/usr/bin/env python3
"""Interactive client for the in-menu MCP server.

One JSON-RPC request per line on 127.0.0.1:48211. Tool results come back as
an MCP content block holding JSON text; this client unwraps it.

    python mcp_client.py                        # list tools
    python mcp_client.py health
    python mcp_client.py players
    python mcp_client.py native_call '{"name":"PLAYER_ID"}'
    python mcp_client.py --repl                 # one tool per line: name {json}
"""
import json
import socket
import sys

HOST = "127.0.0.1"
PORT = 48211


class Client:
    def __init__(self, host=HOST, port=PORT, timeout=30.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.file = self.sock.makefile("rwb")
        self.next_id = 0

    def close(self):
        try:
            self.file.close()
            self.sock.close()
        except OSError:
            pass

    def _send(self, payload):
        self.file.write((json.dumps(payload, separators=(",", ":")) + "\n").encode())
        self.file.flush()

    def _recv(self):
        line = self.file.readline()
        if not line:
            raise ConnectionError("server closed the connection")
        return json.loads(line)

    def rpc(self, method, params=None):
        self.next_id += 1
        payload = {"jsonrpc": "2.0", "id": self.next_id, "method": method}
        if params is not None:
            payload["params"] = params
        self._send(payload)
        reply = self._recv()
        if reply.get("error"):
            raise RuntimeError(reply["error"])
        return reply.get("result")

    def initialize(self):
        result = self.rpc("initialize", {
            "protocolVersion": "2024-11-05",
            "capabilities": {},
            "clientInfo": {"name": "mcp_client.py", "version": "1"},
        })
        # notifications/initialized is a notification: no id, no reply.
        self._send({"jsonrpc": "2.0", "method": "notifications/initialized"})
        return result

    def tools(self):
        return self.rpc("tools/list")["tools"]

    def call(self, name, arguments=None):
        result = self.rpc("tools/call", {"name": name, "arguments": arguments or {}})
        text = result["content"][0]["text"] if result.get("content") else ""
        if result.get("isError"):
            raise RuntimeError(text)
        try:
            return json.loads(text)
        except json.JSONDecodeError:
            return text


def repl(client):
    print("tool [json args], 'tools', or 'quit'")
    while True:
        try:
            line = input("mcp> ").strip()
        except (EOFError, KeyboardInterrupt):
            print()
            return
        if not line:
            continue
        if line in ("quit", "exit", "q"):
            return
        if line in ("tools", "list"):
            for tool in client.tools():
                print(f"{tool['name']:22} {tool['description']}")
            continue
        name, _, rest = line.partition(" ")
        try:
            arguments = json.loads(rest) if rest.strip() else {}
        except json.JSONDecodeError as exc:
            print(f"args are not json: {exc}")
            continue
        try:
            print(json.dumps(client.call(name, arguments), indent=2))
        except Exception as exc:  # noqa: BLE001 - a probe should not die on a tool error
            print(f"error: {exc}")


def main(argv):
    client = Client()
    try:
        client.initialize()
        if len(argv) >= 1 and argv[0] == "--repl":
            repl(client)
            return 0
        if len(argv) >= 1:
            arguments = json.loads(argv[1]) if len(argv) >= 2 else {}
            print(json.dumps(client.call(argv[0], arguments), indent=2))
            return 0
        for tool in client.tools():
            print(f"{tool['name']:22} {tool['description']}")
        return 0
    finally:
        client.close()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
