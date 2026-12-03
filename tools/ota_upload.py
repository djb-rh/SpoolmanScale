#!/usr/bin/env python3
"""Send a firmware image to a scale's /update page in small, paced pieces.

The Tab5 reaches Wi-Fi through its ESP32-C6, and that link drops a connection
that delivers a large burst at once: curl's 64 kB writes got through twice and
then failed three times in a row. Small pieces with a short pause between them
arrive every time, and the pause stays far below the three seconds the web
server waits for the next byte.

    tools/ota_upload.py spoolscale.local .pio/build/tab5/firmware.bin

The scale's maintenance switch has to be on. Exit status 0 when the scale
answered that the image was accepted (it restarts by itself then), 1 when the
upload failed, 2 when the whole image was sent and no answer came back.

Run it from a wired machine when the one at hand is on poor Wi-Fi: the web
server gives up on an upload that brings no byte for a second.
"""

import argparse
import os
import socket
import sys
import time

PIECE_BYTES = 4096
PAUSE_S = 0.06          # about 65 kB/s
SEND_BUFFER_BYTES = 8192
REPLY_WAIT_S = 20
BOUNDARY = "----scaleota7d93b1c4"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("host", help="the scale's name or address")
    parser.add_argument("image", help="firmware.bin to send")
    parser.add_argument("--port", type=int, default=80)
    args = parser.parse_args()

    with open(args.image, "rb") as handle:
        image = handle.read()
    head = (
        f"--{BOUNDARY}\r\n"
        f'Content-Disposition: form-data; name="firmware"; '
        f'filename="{os.path.basename(args.image)}"\r\n'
        "Content-Type: application/octet-stream\r\n\r\n"
    ).encode()
    tail = f"\r\n--{BOUNDARY}--\r\n".encode()
    body = head + image + tail
    request = (
        "POST /update HTTP/1.1\r\n"
        f"Host: {args.host}\r\n"
        f"Content-Type: multipart/form-data; boundary={BOUNDARY}\r\n"
        f"Content-Length: {len(body)}\r\n"
        "Connection: close\r\n\r\n"
    ).encode()

    sock = socket.create_connection((args.host, args.port), timeout=10)
    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, SEND_BUFFER_BYTES)
    sock.settimeout(REPLY_WAIT_S)
    started = time.monotonic()
    try:
        sock.sendall(request)
        shown = -1
        for offset in range(0, len(body), PIECE_BYTES):
            sock.sendall(body[offset:offset + PIECE_BYTES])
            time.sleep(PAUSE_S)
            percent = offset * 100 // len(body)
            if percent // 10 != shown:
                shown = percent // 10
                print(f"  {percent:3d} %  {time.monotonic() - started:5.1f} s", flush=True)
    except OSError as error:
        print(f"connection lost after {time.monotonic() - started:.1f} s: {error}")
        sock.close()
        return 1

    # Everything is with the scale. It answers and restarts, and the restart
    # can win: an image that went through whole and no answer after it has
    # been an accepted one every time so far.
    reply = b""
    try:
        while True:
            chunk = sock.recv(4096)
            if not chunk:
                break
            reply += chunk
    except OSError:
        pass
    finally:
        sock.close()
    if not reply:
        print(f"sent {len(body)} bytes in {time.monotonic() - started:.1f} s; no answer. "
              "If the scale restarted, it took the image: its internal log "
              "(/api/log?src=int) says 'OTA: browser upload complete'.")
        return 2

    status = reply.split(b"\r\n", 1)[0].decode(errors="replace")
    accepted = b"class='fw-ok'" in reply
    print(f"sent {len(body)} bytes in {time.monotonic() - started:.1f} s; "
          f"{status}; {'accepted, restarting' if accepted else 'NOT accepted'}")
    return 0 if accepted else 1


if __name__ == "__main__":
    sys.exit(main())
