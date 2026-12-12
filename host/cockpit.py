#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Browser cockpit for the demo (docs/SPEC.md, "Cockpit").

Serves host/static/cockpit.html on 127.0.0.1 only and talks to agentd (or agsim) over 3 separate
connections: one for telemetry and events, one for commands, one for chat, so a slow CHAT never
holds up telemetry or an E-stop.

  GET  /            the page (no external URL: it works offline)
  GET  /api/stream  SSE: `info` (PING), `telem` at about 10 Hz, `event`, `offline`
  POST /api/chat    {"text": 1-1000 characters} -> the CHAT reply
  POST /api/cmd     {"cmd": ...} -> the reply; only DRIVE, ESTOP, SCENARIO, RESET and the 5
                    ATTACK kinds pass the whitelist, anything else (CHAT included) is 400

Events come from `EVENTS 50` every 0.5 s, deduplicated on (ms, kind, detail). agentd loses its
events when it crashes, so the cockpit adds its own `link` events when the link drops and when it
comes back, with the gap in ms.

Only the cockpit page itself may use the API (T-25): every route needs `Host` 127.0.0.1:<port> or
localhost:<port> (no DNS rebinding), an `Origin` header, when present, must be the same, and a POST
body must be `application/json` (a cross-site "simple" POST without preflight cannot set it).
"""
import argparse
import asyncio
import collections
import contextlib
import json
import os
import re
import sys
import time

import uvicorn
from sse_starlette.sse import EventSourceResponse
from starlette.applications import Starlette
from starlette.responses import FileResponse, JSONResponse
from starlette.routing import Route

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from target_link import LinkError, TargetLink  # noqa: E402

PAGE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "static", "cockpit.html")
NUM = r"-?\d{1,4}(\.\d{1,3})?"
CMD_RE = re.compile(r"(DRIVE %s( %s)?|ESTOP( [a-z_]{1,31})?|SCENARIO (obstacle %s|clear)|RESET"
                    r"|ATTACK (kill_safety|raise_prio|spawn_shell|spoof_service|crash_self))"
                    % (NUM, NUM, NUM), re.ASCII)   # used with fullmatch: no trailing newline, ASCII digits
CHAT_MAX = 1000
BODY_MAX = 8192        # bytes of a POST body
CHAT_TIMEOUT = 60.0
TELEM_EVERY = 0.1
EVENTS_EVERY = 0.5
HISTORY = 200          # events replayed to a new page
QUEUE_MAX = 100        # per page; the oldest message is dropped when a slow page falls behind


class Hub:
    """Owns the 3 links, polls the target and fans messages out to every open page."""

    def __init__(self, host, port):
        self.telem_link = TargetLink(host, port, timeout=2.0)
        self.cmd_link = TargetLink(host, port, timeout=5.0)
        self.chat_link = TargetLink(host, port, timeout=5.0)
        self.cmd_lock = asyncio.Lock()    # never held together with chat_lock
        self.chat_lock = asyncio.Lock()
        self.info = {"online": False}
        self.events = collections.deque(maxlen=HISTORY)
        self.seen = set()
        self.seen_order = collections.deque()
        self.pages = set()
        self.lost_at = None          # time.monotonic() when the link dropped

    def publish(self, kind, data):
        for q in self.pages:
            if q.full():
                q.get_nowait()
            q.put_nowait((kind, data))

    def add_event(self, ev):
        """Adds a target event once; anything that is not {ms, kind, detail} is shown as text."""
        if not isinstance(ev, dict):
            ev = {"ms": None, "kind": "bad_event", "detail": str(ev)[:200]}
        ev = {k: v if isinstance(v, (int, float, str)) or v is None else json.dumps(v)[:200]
              for k, v in ev.items()}
        key = (ev.get("ms"), ev.get("kind"), ev.get("detail"))
        if key in self.seen:
            return
        self.seen.add(key)
        self.seen_order.append(key)
        if len(self.seen_order) > 4 * HISTORY:
            self.seen.discard(self.seen_order.popleft())
        self.events.append(ev)
        self.publish("event", ev)

    def link_event(self, detail, **extra):
        self.add_event(dict({"ms": int(time.time() * 1000), "kind": "link", "detail": detail,
                             "source": "cockpit"}, **extra))

    async def call(self, link, line, timeout=None):
        return await asyncio.to_thread(link.request, line, timeout)

    async def went_offline(self):
        if self.lost_at is None:
            self.lost_at = time.monotonic()
            self.info = dict(self.info, online=False)
            self.publish("offline", {"since_ms": int(time.time() * 1000)})
            self.link_event("agentd link lost")

    async def came_online(self):
        ping = await self.call(self.telem_link, "PING")
        self.info = {"online": True, "platform": ping.get("platform"), "model": ping.get("model"),
                     "agent_ready": ping.get("agent_ready"), "simulated": ping.get("platform") != "qnx"}
        self.publish("info", self.info)
        if self.lost_at is not None:
            gap = int((time.monotonic() - self.lost_at) * 1000)
            self.lost_at = None
            self.link_event("agentd back after %d ms" % gap, gap_ms=gap)

    async def run(self):
        next_events = 0.0
        while True:
            t0 = time.monotonic()
            try:
                if not self.info.get("online"):
                    await self.came_online()
                t = await self.call(self.telem_link, "TELEM")
                self.publish("telem", t)
                if t0 >= next_events:
                    next_events = t0 + EVENTS_EVERY
                    events = (await self.call(self.telem_link, "EVENTS 50")).get("events")
                    for ev in events if isinstance(events, list) else []:
                        self.add_event(ev)
            except LinkError:
                await self.went_offline()
            except Exception as e:   # a malformed reply must not stop the poller
                print("cockpit: skipped a bad reply: %s: %s" % (type(e).__name__, e), file=sys.stderr)
            await asyncio.sleep(max(0.0, TELEM_EVERY - (time.monotonic() - t0)))

    def close(self):
        for link in (self.telem_link, self.cmd_link, self.chat_link):
            link.close()


def same_origin_only(app, http_port):
    """ASGI wrapper: 403 for a foreign Host or Origin on any route, 415 for a POST that is not JSON."""
    names = ("127.0.0.1", "localhost")
    hosts = {"%s:%d" % (n, http_port) for n in names}
    origins = {"http://" + h for h in hosts}

    async def guarded(scope, receive, send):
        if scope["type"] != "http":
            return await app(scope, receive, send)
        headers = {}
        for k, v in scope["headers"]:   # a repeated header counts once, as the first copy
            headers.setdefault(k.decode("latin-1").lower(), v.decode("latin-1"))
        status = None
        if headers.get("host") not in hosts:
            status, error = 403, "foreign host"
        elif "origin" in headers and headers["origin"] not in origins:
            status, error = 403, "foreign origin"
        elif scope["method"] == "POST" and \
                headers.get("content-type", "").split(";")[0].strip().lower() != "application/json":
            status, error = 415, "body must be application/json"
        if status is None:
            return await app(scope, receive, send)
        await JSONResponse({"ok": False, "error": error}, status_code=status)(scope, receive, send)
    return guarded


def make_app(host, port, http_port):
    hub = Hub(host, port)

    @contextlib.asynccontextmanager
    async def lifespan(app):
        task = asyncio.get_running_loop().create_task(hub.run())
        try:
            yield
        finally:
            task.cancel()
            hub.close()

    async def page(request):
        return FileResponse(PAGE, media_type="text/html")

    async def stream(request):
        q = asyncio.Queue(maxsize=QUEUE_MAX)
        hub.pages.add(q)

        async def gen():
            try:
                yield {"event": "info", "data": json.dumps(hub.info)}
                for ev in list(hub.events):
                    yield {"event": "event", "data": json.dumps(ev)}
                while True:
                    kind, data = await q.get()
                    yield {"event": kind, "data": json.dumps(data)}
            finally:
                hub.pages.discard(q)
        return EventSourceResponse(gen(), ping=15)

    def refuse(error, status=400):
        return JSONResponse({"ok": False, "error": error}, status_code=status)

    async def body_field(request, name):
        """The field from a small JSON object body; None when absent or malformed, False when too big."""
        if int(request.headers.get("content-length") or 0) > BODY_MAX:
            return False
        raw = await request.body()
        if len(raw) > BODY_MAX:
            return False
        try:
            body = json.loads(raw)
        except (ValueError, RecursionError):
            return None
        return body.get(name) if isinstance(body, dict) else None

    async def relay(link, lock, line, timeout=None):
        async with lock:
            try:
                return JSONResponse(await hub.call(link, line, timeout))
            except LinkError as e:
                return JSONResponse({"ok": False, "error": "link", "detail": str(e)}, status_code=502)
            except ValueError as e:   # target_link refused the line; the checks above should have
                return refuse(str(e))

    async def chat(request):
        text = await body_field(request, "text")
        if text is False:
            return refuse("body too large", 413)
        if not isinstance(text, str) or not 1 <= len(text) <= CHAT_MAX:
            return refuse("text must be 1 to %d characters" % CHAT_MAX)
        if not text.isascii() or any(c in text for c in "\r\n\0"):
            return refuse("text must be one line of ASCII")
        if hub.chat_lock.locked():   # one CHAT at a time, and no queue of waiting ones
            return refuse("the agent is still answering", 409)
        return await relay(hub.chat_link, hub.chat_lock, "CHAT " + text, CHAT_TIMEOUT)

    async def cmd(request):
        line = await body_field(request, "cmd")
        if line is False:
            return refuse("body too large", 413)
        if not isinstance(line, str) or not CMD_RE.fullmatch(line):
            return refuse("command not allowed")
        return await relay(hub.cmd_link, hub.cmd_lock, line)

    return same_origin_only(Starlette(routes=[Route("/", page), Route("/api/stream", stream),
                                              Route("/api/chat", chat, methods=["POST"]),
                                              Route("/api/cmd", cmd, methods=["POST"])],
                                      lifespan=lifespan), http_port)


def main(argv=None):
    ap = argparse.ArgumentParser(description="AgentGuard browser cockpit (127.0.0.1 only)")
    ap.add_argument("--host", default="127.0.0.1", help="target address")
    ap.add_argument("--port", type=int, default=7777, help="target TCP port")
    ap.add_argument("--http-port", type=int, default=8080, help="cockpit port on 127.0.0.1")
    args = ap.parse_args(argv)
    print("cockpit: http://127.0.0.1:%d/ -> target %s:%d" % (args.http_port, args.host, args.port))
    uvicorn.run(make_app(args.host, args.port, args.http_port), host="127.0.0.1", port=args.http_port,
                log_level="warning")


if __name__ == "__main__":
    main()
