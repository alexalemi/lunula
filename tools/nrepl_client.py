#!/usr/bin/env python3
"""A tiny nREPL client: send messages to a Lunula --nrepl server and print every reply. For tests and scripting.
usage: nrepl_client.py PORT 'json message' ...   (each message a JSON object; replies printed as JSON lines)"""
import json, socket, sys

def enc(v):
    if isinstance(v, bool): v = int(v)
    if isinstance(v, int): return b'i%de' % v
    if isinstance(v, str): v = v.encode()
    if isinstance(v, bytes): return b'%d:' % len(v) + v
    if isinstance(v, list): return b'l' + b''.join(enc(x) for x in v) + b'e'
    if isinstance(v, dict): return b'd' + b''.join(enc(k) + enc(v[k]) for k in sorted(v)) + b'e'
    raise TypeError(v)

class Partial(Exception): pass

def dec(b, i=0):
    if i >= len(b): raise Partial
    c = b[i:i+1]
    if c == b'i':
        j = b.find(b'e', i)
        if j < 0: raise Partial
        return int(b[i+1:j]), j + 1
    if c in (b'l', b'd'):
        i += 1; items = []
        while True:
            if i >= len(b): raise Partial
            if b[i:i+1] == b'e': break
            x, i = dec(b, i); items.append(x)
        return (items if c == b'l' else dict(zip(items[::2], items[1::2]))), i + 1
    j = b.find(b':', i)
    if j < 0: raise Partial
    n = int(b[i:j])
    if j + 1 + n > len(b): raise Partial
    return b[j+1:j+1+n].decode('utf-8', 'replace'), j + 1 + n

def session(port):
    s = socket.create_connection(('127.0.0.1', port)); s.settimeout(30); buf = b''
    def req(m):
        nonlocal buf
        s.sendall(enc(m)); out = []
        while True:
            try: v, i = dec(buf); buf = buf[i:]
            except Partial:
                d = s.recv(65536)
                if not d: raise SystemExit('server closed the connection')
                buf += d; continue
            out.append(v)
            if 'done' in v.get('status', []): return out
    return req

if __name__ == '__main__':
    req = session(int(sys.argv[1]))
    for a in sys.argv[2:]:
        for r in req(json.loads(a)): print(json.dumps(r), flush=True)
