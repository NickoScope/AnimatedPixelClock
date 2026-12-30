"""A door for a real Sense into a twin's talk. A twin's own UDP doors (tw.sh: 4231, 4232) open on this computer only;
a Sense sends by the home's Wi-Fi. This listens on every address and hands on, one way.

    udp_door.py 4242 4232        what comes to this computer's 4242 goes to the second twin's port of a talk
Then tell that twin to name this door: {"op":"set","mediaHost":"THIS COMPUTER'S ADDRESS","mediaPort":4242}.
"""
import socket, sys, time
a, b = int(sys.argv[1]), int(sys.argv[2])
i = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); i.bind(("0.0.0.0", a)); o = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
n, t = 0, time.time(); print("door %d -> 127.0.0.1:%d" % (a, b), flush=True)
while True:
    d, who = i.recvfrom(2048); o.sendto(d, ("127.0.0.1", b)); n += 1
    if time.time() - t > 5: print("%d packets so far, the last from %s" % (n, who[0]), flush=True); t = time.time()
