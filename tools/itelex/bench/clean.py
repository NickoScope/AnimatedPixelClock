"""Empty the boxes of the two twins before a trial: a box of 40 unread telegrams takes no more, as it should."""
import json, sys, time, urllib.request as U
def c(p, b=None):
    for _ in range(8):
        try: return json.loads(U.urlopen(U.Request("http://127.0.0.1:%d/api/telex" % p, json.dumps(b).encode() if b else None, {"Content-Type": "application/json"}), timeout=20).read())
        except OSError: time.sleep(2)
    return {}
for p in (8181, 8281):
    for _ in range(60):
        box = c(p).get("box", [])
        if not box: break
        c(p, {"op": "remove", "id": box[0]["id"]})
    print(p, "left in the box:", len(c(p).get("box", [])))
