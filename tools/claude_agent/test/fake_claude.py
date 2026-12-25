#!/usr/bin/env python3
"""A stand-in for api.anthropic.com: a fixed script, no model behind it.

It proves the plumbing end to end (curl, SSE, the tool loop, live data, the
scene's trial and its correction), not what Claude would say. Its answer quotes
the first aircraft from the real tool result, so a broken round trip shows."""
import http.server, json, pathlib, re, sys

SCENE = (pathlib.Path(__file__).parent / "demo_plane.lua").read_text(encoding="utf-8")
LOG = []


def sse(kind, **kw):
    return f"event: {kind}\ndata: {json.dumps(dict(type=kind, **kw), ensure_ascii=False)}\n\n"


def message(blocks, stop):
    out = sse("message_start", message={"id": "msg_fake", "type": "message", "role": "assistant", "content": [],
                                        "usage": {"input_tokens": 1000, "output_tokens": 1}})
    for i, b in enumerate(blocks):
        if b["type"] == "text":
            out += sse("content_block_start", index=i, content_block={"type": "text", "text": ""})
            deltas = [{"type": "text_delta", "text": b["text"][k:k + 9]} for k in range(0, len(b["text"]), 9)]
        else:
            j = json.dumps(b["input"], ensure_ascii=False)
            out += sse("content_block_start", index=i, content_block={"type": "tool_use", "id": b["id"], "name": b["name"], "input": {}})
            deltas = [{"type": "input_json_delta", "partial_json": j[k:k + 40]} for k in range(0, len(j), 40)]
        for d in deltas:
            out += sse("content_block_delta", index=i, delta=d)
        out += sse("content_block_stop", index=i)
    return out + sse("message_delta", delta={"stop_reason": stop, "stop_sequence": None}, usage={"output_tokens": 200}) + sse("message_stop")


def tool(i, name, **kw):
    return {"type": "tool_use", "id": f"toolu_{i}", "name": name, "input": kw}


def reply(req):
    results = [b for m in req["messages"] if m["role"] == "user" and isinstance(m["content"], list) for b in m["content"]]
    drew = [b for b in results if "сцен" in b["content"]]
    if not results:
        return message([tool(1, "get_aircraft"), tool(2, "get_air_quality"), tool(3, "get_ships")], "tool_use")
    if not drew:
        return message([tool(4, "draw_scene", lua="function draw()\n  px.plane(64, 20)\nend", period_s=8)], "tool_use")
    if len(drew) == 1:
        assert drew[0].get("is_error") and "plane" in drew[0]["content"], drew[0]
        return message([tool(5, "draw_scene", lua=SCENE, period_s=8)], "tool_use")
    planes = results[0]["content"]
    m = re.search(r'"рейс":"([^"]+)".*?"до_него_км":(\d+)', planes)
    text = f"Ближе всех {m[1]}, до него {m[2]} км." if m else "Сейчас самолётов рядом нет."
    return message([{"type": "text", "text": "**Проверка.** " + text}], "end_turn")


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_POST(self):
        req = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        assert self.path == "/v1/messages" and self.headers["anthropic-version"] and self.headers["x-api-key"]
        assert "temperature" not in req and req["stream"] is True
        names = [t["name"] for t in req["tools"]]
        LOG.append(names)
        print(f"request {len(LOG)}: {req['model']}, {len(json.dumps(req, ensure_ascii=False).encode())} B, tools {names}", file=sys.stderr, flush=True)
        for m in req["messages"]:
            if m["role"] == "user" and isinstance(m["content"], list) and m is req["messages"][-1]:
                for b in m["content"]:
                    print("   ", "ERR" if b.get("is_error") else "ok ", b["content"][:230], file=sys.stderr, flush=True)
        body = reply(req).encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Transfer-Encoding", "chunked")
        self.end_headers()
        for k in range(0, len(body), 700):
            c = body[k:k + 700]
            self.wfile.write(b"%x\r\n" % len(c) + c + b"\r\n")
        self.wfile.write(b"0\r\n\r\n")

    def log_message(self, *a):
        pass


if __name__ == "__main__":
    s = http.server.HTTPServer(("127.0.0.1", int(sys.argv[1]) if len(sys.argv) > 1 else 0), H)
    print(s.server_address[1], flush=True)
    s.serve_forever()
