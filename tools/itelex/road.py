#!/usr/bin/env python3
"""A road between two twins: what comes to HOST:port goes to 127.0.0.1:port. A twin's network does not see this computer's loopback.
  road.py HOST port [port ...] [--cut-after BYTES]     --cut-after: the first connection of each port is broken off after so many bytes"""
import socket, sys, threading
a = sys.argv[1:]; cut = int(a[a.index("--cut-after") + 1]) if "--cut-after" in a else 0
if cut: del a[a.index("--cut-after"):a.index("--cut-after") + 2]
def pipe(x, y, left):
    try:
        while True:
            d = x.recv(4096)
            if not d: break
            if left is not None:
                left[0] -= len(d)
                if left[0] < 0: print("cut", flush=True); break
            y.sendall(d)
    except OSError: pass
    for s in (x, y):
        try: s.shutdown(2)
        except OSError: pass
def serve(port):
    s = socket.create_server((a[0], port)); first = bool(cut)
    while True:
        c, _ = s.accept()
        try: t = socket.create_connection(("127.0.0.1", port), 5)
        except OSError: c.close(); continue
        left = [cut] if first else None; first = False
        for x, y, l in ((c, t, left), (t, c, None)): threading.Thread(target=pipe, args=(x, y, l), daemon=True).start()
for p in a[1:]: threading.Thread(target=serve, args=(int(p),), daemon=True).start()
threading.Event().wait()
