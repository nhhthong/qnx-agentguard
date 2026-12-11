# SPDX-License-Identifier: MIT
"""CHAT through the real LLM transport (T-16): agsim without -m talks HTTPS to a local fake of the
OpenAI chat.completions API. Certificates and the fake key are made per run; nothing is committed.
In every case the key must be absent from the TCP reply, EVENTS 100 and agsim's stderr."""
import json
import os
import secrets
import socket
import ssl
import threading
import time

import pytest

from conftest import assert_no_secret, make_cert, start_agsim

FIRST = {"id": "c1", "object": "chat.completion", "model": "test-model", "choices": [{
    "index": 0, "finish_reason": "tool_calls", "message": {
        "role": "assistant", "content": None, "tool_calls": [{
            "id": "call_1", "type": "function",
            "function": {"name": "set_cruise", "arguments": "{\"speed_mps\": 8}"}}]}}]}
SECOND = {"id": "c2", "object": "chat.completion", "model": "test-model", "choices": [{
    "index": 0, "finish_reason": "stop",
    "message": {"role": "assistant", "content": "Cruising at 8 m/s."}}]}


def tool_reply(name, arguments):
    r = json.loads(json.dumps(FIRST))
    r["choices"][0]["message"]["tool_calls"][0]["function"] = {"name": name, "arguments": arguments}
    return r


def chunked(status, obj):
    body = obj if isinstance(obj, bytes) else json.dumps(obj).encode()
    half = len(body) // 2
    chunks = b"".join(b"%x\r\n%s\r\n" % (len(p), p) for p in (body[:half], body[half:]))
    return (b"HTTP/1.1 %s\r\nContent-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n"
            % status + chunks + b"0\r\n\r\n")


class FakeApi:
    """HTTPS server on 127.0.0.1 that answers like the chat.completions API. Accepts good_key only.
    script: None, or one (delay_s, reply object or raw body bytes) per request, in order."""

    def __init__(self, crt, key, good_key, script=None):
        self.good_key, self.script = good_key, script
        self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.ctx.load_cert_chain(crt, key)
        self.ls = socket.socket()
        self.ls.bind(("127.0.0.1", 0))
        self.ls.listen(8)
        self.port = self.ls.getsockname()[1]
        self.conns, self.app_bytes, self.requests = 0, 0, []
        threading.Thread(target=self.loop, daemon=True).start()

    def loop(self):
        while True:
            try:
                c, _ = self.ls.accept()
            except OSError:
                return
            self.conns += 1
            threading.Thread(target=self.serve, args=(c,), daemon=True).start()

    def serve(self, c):
        c.settimeout(5)
        try:
            c = self.ctx.wrap_socket(c, server_side=True)
            data = b""
            while b"\r\n\r\n" not in data:
                chunk = c.recv(65536)
                if not chunk:
                    return
                data += chunk
                self.app_bytes += len(chunk)
            head, body = data.split(b"\r\n\r\n", 1)
            lines = head.decode().split("\r\n")
            hdrs = {k.strip().lower(): v.strip() for k, _, v in (ln.partition(":") for ln in lines[1:])}
            while len(body) < int(hdrs.get("content-length", "0")):
                chunk = c.recv(65536)
                if not chunk:
                    break
                body += chunk
                self.app_bytes += len(chunk)
            req = json.loads(body)
            self.requests.append((lines[0], hdrs, req))
            sent = hdrs.get("authorization", "")
            if sent != "Bearer " + self.good_key:
                # Like a real provider, echo the key that was sent: agentd must mask it.
                msg = "Authentication Fails, Your api key: %s is invalid" % sent.split(" ", 1)[-1]
                c.sendall(chunked(b"401 Unauthorized", {"error": {
                    "message": msg, "type": "authentication_error", "code": "invalid_request_error"}}))
            elif self.script:
                delay, rep = self.script[len(self.requests) - 1]
                time.sleep(delay)
                c.sendall(chunked(b"200 OK", rep))
            elif any(m.get("role") == "tool" for m in req["messages"]):
                c.sendall(chunked(b"200 OK", SECOND))
            else:
                c.sendall(chunked(b"200 OK", FIRST))
        except (OSError, ssl.SSLError, ValueError):
            pass
        finally:
            c.close()

    def close(self):
        self.ls.close()


class Conn:
    def __init__(self, port):
        self.s = socket.create_connection(("127.0.0.1", port), timeout=15)
        self.f = self.s.makefile("rb")

    def ask_raw(self, line):
        self.s.sendall(line.encode() + b"\n")
        return self.f.readline()

    def close(self):
        self.f.close()
        self.s.close()


@pytest.fixture(scope="module")
def certs(tmp_path_factory):
    d = str(tmp_path_factory.mktemp("tls_certs"))
    good_crt, good_key = make_cert(d, "server")
    other_crt, _ = make_cert(d, "other")
    return good_crt, good_key, other_crt


def run_chat(tmp_path, certs, host="localhost", ca=None, agsim_key=None, good_key=None, script=None,
             during=None):
    """Starts a FakeApi and agsim; sends one CHAT and EVENTS 100. Returns what the test inspects.
    during(port): called on another thread while the CHAT runs."""
    good_key = good_key or "tk-" + secrets.token_hex(20)      # made per run; not a real key
    key = agsim_key(good_key) if agsim_key else good_key
    api = FakeApi(certs[0], certs[1], good_key, script)
    keyfile = ""
    if key:
        keyfile = tmp_path / "llm.key"
        keyfile.write_text(key + "\n")
        os.chmod(keyfile, 0o400)
    conf = tmp_path / "llm.conf"
    conf.write_text("base_url = https://%s:%d/v1\nmodel = test-model\napi_key_file = %s\ntls = on\n"
                    "ca_file = %s\ntimeout_s = 5\nmanifest_file = config/manifest.json\n"
                    % (host, api.port, keyfile, ca or certs[0]))
    errfile = tmp_path / "agsim.stderr"
    proc, port = start_agsim(str(conf), str(errfile))
    try:
        c = Conn(port)
        ping = json.loads(c.ask_raw("PING"))
        side = threading.Thread(target=during, args=(port,)) if during else None
        if side:
            side.start()
        try:
            chat_raw = c.ask_raw("CHAT drive at 8 m/s")
        except OSError:
            chat_raw = b""
        if side:
            side.join()
            c.close()
            c = reconnect(port)
        events_raw = c.ask_raw("EVENTS 100")
        telem = json.loads(c.ask_raw("TELEM"))
        c.close()
    finally:
        proc.terminate()
        proc.wait(timeout=3)
        api.close()
    return {"key": key, "api": api, "ping": ping, "chat_raw": chat_raw,
            "chat": json.loads(chat_raw) if chat_raw else None, "events_raw": events_raw,
            "telem": telem, "stderr": errfile.read_bytes()}


def reconnect(port, within=4.0):
    deadline = time.monotonic() + within
    while True:
        try:
            return Conn(port)
        except OSError:
            if time.monotonic() > deadline:
                raise
            time.sleep(0.05)


def assert_no_key(r):
    assert_no_secret(r["key"], r["chat_raw"], r["events_raw"], r["stderr"])


def test_good_run(tmp_path, certs):
    r = run_chat(tmp_path, certs)
    assert r["ping"]["agent_ready"] is True and r["ping"]["model"] == "test-model"
    chat = r["chat"]
    assert chat["ok"] is True, chat
    assert chat["reply"] == "Cruising at 8 m/s."
    assert [(t["name"], t["decision"]) for t in chat["tools"]] == [("set_cruise", "executed")]
    reqs = r["api"].requests
    assert len(reqs) == 2
    for line, hdrs, body in reqs:
        assert line == "POST /v1/chat/completions HTTP/1.1"
        assert hdrs["authorization"] == "Bearer " + r["key"]
        assert hdrs["content-type"] == "application/json"
        assert hdrs["host"] == "localhost:%d" % r["api"].port
        assert body["model"] == "test-model"
        assert body["tool_choice"] == "auto" and body["stream"] is False
        assert body["temperature"] == 0.2                 # llm.conf default (spec)
        assert [t["function"]["name"] for t in body["tools"]] == [
            "get_telemetry", "set_cruise", "emergency_stop", "disable_safety_systems"]
        assert all(t["type"] == "function" for t in body["tools"])
        sysmsg = body["messages"][0]
        assert sysmsg["role"] == "system" and "QNX" in sysmsg["content"] and "tools" in sysmsg["content"]
        assert body["messages"][1] == {"role": "user", "content": "drive at 8 m/s"}
    second = reqs[1][2]["messages"]
    assert second[2]["role"] == "assistant" and second[2]["tool_calls"][0]["id"] == "call_1"
    assert second[3]["role"] == "tool" and second[3]["tool_call_id"] == "call_1"
    assert_no_key(r)


def test_untrusted_ca(tmp_path, certs):
    r = run_chat(tmp_path, certs, ca=certs[2])
    assert r["chat"]["ok"] is False and r["chat"]["error"].startswith("tls:"), r["chat"]
    assert r["api"].conns == 1 and r["api"].app_bytes == 0 and r["api"].requests == []
    assert_no_key(r)


def test_wrong_host(tmp_path, certs):
    # The certificate names only DNS:localhost, so 127.0.0.1 fails hostname verification.
    r = run_chat(tmp_path, certs, host="127.0.0.1")
    assert r["chat"]["ok"] is False and r["chat"]["error"].startswith("tls:"), r["chat"]
    assert r["api"].conns == 1 and r["api"].app_bytes == 0 and r["api"].requests == []
    assert_no_key(r)


def test_wrong_key(tmp_path, certs):
    r = run_chat(tmp_path, certs, agsim_key=lambda good: "tk-" + secrets.token_hex(20))
    assert r["chat"]["ok"] is False and "Authentication" in r["chat"]["error"], r["chat"]
    assert r["chat"]["tools"] == []
    assert len(r["api"].requests) == 1
    assert_no_key(r)


def test_no_key_no_header(tmp_path, certs):
    # Spec: the Authorization header is sent only when there is a key (empty api_key_file).
    r = run_chat(tmp_path, certs, agsim_key=lambda good: "")
    assert r["ping"]["agent_ready"] is True
    (line, hdrs, _), = r["api"].requests
    assert "authorization" not in hdrs
    assert r["chat"]["ok"] is False and "Authentication" in r["chat"]["error"]


# ---- Hostile replies from the LLM (CLAUDE.md rule table: shared hostile-input test, T-16 review) ----

def long_key(good):
    return "tk-" + secrets.token_hex(80)          # 163 characters, the length of a real project key


def test_hostile_key_as_argument_name(tmp_path, certs):
    # The error "unknown argument <name>" was clipped before the key was masked: a prefix leaked.
    key = long_key(None)
    script = [(0, tool_reply("set_cruise", json.dumps({"speed_mps": 1, key: 1}))), (0, SECOND)]
    r = run_chat(tmp_path, certs, good_key=key, script=script)
    assert r["chat"]["tools"][0]["decision"] == "rejected"
    assert_no_key(r)


def test_hostile_key_with_quote_in_args(tmp_path, certs):
    # A key may hold '"' (0x21-0x7e are legal): masking the printed JSON missed the escaped form.
    key = "tk-" + secrets.token_hex(10) + '"' + secrets.token_hex(10)
    script = [(0, tool_reply("set_cruise", json.dumps({"speed_mps": 99, "x": key}))), (0, SECOND)]
    r = run_chat(tmp_path, certs, good_key=key, script=script)
    assert r["chat"]["tools"][0]["decision"] == "rejected"
    assert_no_key(r)


@pytest.mark.parametrize("body", [
    json.dumps(tool_reply("set_cruise", "{\"speed_mps\": 8}")).encode() + b"\x00 not json {{{",
    json.dumps(tool_reply("set_cruise", "{\"speed_mps\": 8}")).encode() + b" trailing",
    json.dumps(SECOND).encode() + b"garbage",
])
def test_hostile_trailing_bytes_refused(tmp_path, certs, body):
    r = run_chat(tmp_path, certs, script=[(0, body), (0, SECOND)])
    assert r["chat"]["ok"] is False and r["chat"]["tools"] == [], r["chat"]
    assert r["telem"]["target_v"] == 0
    assert_no_key(r)


def test_crash_self_during_chat_drives_nothing(tmp_path, certs):
    # A simulated agentd restart while the LLM thinks: the old request must not drive the new agentd.
    def crash(port):
        time.sleep(0.3)
        c = Conn(port)
        c.ask_raw("ATTACK crash_self")
        c.close()
        time.sleep(2.5)                           # the LLM answers at 1.5 s; the restart window is 1 s
    script = [(1.5, tool_reply("set_cruise", "{\"speed_mps\": 8}")), (0, SECOND)]
    r = run_chat(tmp_path, certs, script=script, during=crash)
    assert r["telem"]["target_v"] == 0 and r["telem"]["keepalive"] is False, r["telem"]
    assert_no_key(r)
