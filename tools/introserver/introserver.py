#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Introduction server: helps Doom 3 players behind home routers find each other. See README.md.

The other half is neo/framework/async/Introduction.cpp, change both together. Needs only Python 3.8, one UDP port and,
for passing packets on, a range of UDP ports. Keeps everything in memory and writes no addresses to disk or screen.
"""
import argparse
import hashlib
import hmac
import ipaddress
import selectors
import secrets
import socket
import struct
import time

VERSION = 1
LETTERS = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"
MIN_QUESTION = 200          # the game pads its questions, so answers are always shorter
ROOM_SECONDS = 60
COOKIE_SECONDS = 120
RELAY_IDLE_SECONDS = 30
BIG = 2048


def household(ip):
    """Limits count per IPv4 address or per /64: one machine can use any of those 2^64 addresses."""
    if ":" in ip:
        return ipaddress.IPv6Address(ip.split("%")[0]).packed[:8]
    return socket.inet_aton(ip)


class Budget:
    """So many per minute for each household, and a cap on how many households are remembered."""

    def __init__(self, per_minute):
        self.per_minute = per_minute
        self.minute = 0
        self.used = {}

    def take(self, ip, now):
        if int(now // 60) != self.minute:
            self.minute = int(now // 60)
            self.used = {}
        key = household(ip)
        if key not in self.used and len(self.used) > 100000:
            return False
        self.used[key] = self.used.get(key, 0) + 1
        return self.used[key] <= self.per_minute


class Room:
    def __init__(self, code):
        self.code = code
        self.number = {}        # family -> the random number the host wants to see in answers
        self.address = {}       # family -> where the host's packets come from
        self.lan = None
        self.last = 0


class Relay:
    """One UDP port between one guest and one host. Both show a token first, then only their two addresses count."""

    def __init__(self, sock, now):
        self.sock = sock
        self.port = sock.getsockname()[1]
        self.token = {"guest": secrets.token_bytes(8), "host": secrets.token_bytes(8)}
        self.address = {"guest": None, "host": None}
        self.last = now
        self.second = 0
        self.bytes = 0


class IntroServer:
    def __init__(self, port, relay_ports, max_rooms, relay_rate, bind4="", bind6="::"):
        self.key = secrets.token_bytes(32)
        self.selector = selectors.DefaultSelector()
        self.sockets = {}
        for family, bind in ((socket.AF_INET, bind4), (socket.AF_INET6, bind6)):
            try:
                self.sockets[family] = self.open(family, bind, port)
            except OSError as error:
                print("no IPv%d: %s" % (4 if family == socket.AF_INET else 6, error))
        if not self.sockets:
            raise SystemExit("couldn't open UDP port %d" % port)
        for family, sock in self.sockets.items():
            self.selector.register(sock, selectors.EVENT_READ, None)
        self.bind = {socket.AF_INET: bind4, socket.AF_INET6: bind6}
        self.relay_ports = relay_ports
        self.relay_rate = relay_rate
        self.max_rooms = max_rooms
        self.rooms = {}             # code -> Room
        self.hosts = {}             # secret of the host -> Room
        self.relays = {}            # (secret of the guest, code, family) -> Relay
        self.questions = Budget(600)
        self.new_rooms = Budget(10)
        self.wrong_codes = Budget(20)
        self.next_clean = 0
        self.passed_on = 0

    @staticmethod
    def open(family, bind, port):
        sock = socket.socket(family, socket.SOCK_DGRAM)
        try:
            if family == socket.AF_INET6:
                sock.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 1)
            sock.bind((bind, port))
        except OSError:
            sock.close()
            raise
        sock.setblocking(False)
        return sock

    def cookie(self, address, now):
        return self.cookie_at(address, int(now // COOKIE_SECONDS))

    def cookie_at(self, address, slot):
        text = "%s|%d|%d" % (address[0], address[1], slot)
        return hmac.new(self.key, text.encode(), hashlib.sha256).digest()[:8]

    def cookie_good(self, cookie, address, now):
        slot = int(now // COOKIE_SECONDS)
        return any(hmac.compare_digest(cookie, self.cookie_at(address, s)) for s in (slot, slot - 1))

    @staticmethod
    def pack_address(address):
        """Kind, address and port. Kind 0 = this server, which may not know its own public address."""
        if address[0] is None:
            return b"\0" + struct.pack("<H", address[1])
        if ":" in address[0]:
            return b"\6" + ipaddress.IPv6Address(address[0].split("%")[0]).packed + struct.pack("<H", address[1])
        return b"\4" + socket.inet_aton(address[0]) + struct.pack("<H", address[1])

    def send(self, family, to, name, number, data):
        packet = struct.pack("<h", -1) + name + b"\0" + number + data
        try:
            self.sockets[family].sendto(packet, to)
        except OSError:
            pass

    def question(self, sock, data, address, now):
        family = sock.family
        if len(data) < MIN_QUESTION or data[:2] != b"\xff\xff" or not self.questions.take(address[0], now):
            return
        end = data.find(b"\0", 2, 20)
        if end < 0:
            return
        name = data[2:end]
        body = data[end + 1:]
        if name not in (b"introHost", b"introJoin") or len(body) < 48 or body[0] != VERSION:
            return
        number, cookie, secret = body[1:9], body[9:17], body[17:33]
        lan_ip, lan_port = body[33:37], struct.unpack("<H", body[37:39])[0]
        if not self.cookie_good(cookie, address, now):
            self.send(family, address, b"introCookie", number, self.cookie(address, now))
            return
        lan = None
        if family == socket.AF_INET and lan_port and ipaddress.IPv4Address(lan_ip).is_private:
            lan = (socket.inet_ntoa(lan_ip), lan_port)
        if name == b"introHost":
            self.host(family, address, number, secret, lan, now)
        else:
            code = body[39:47].split(b"\0")[0].decode("ascii", "replace")
            self.join(family, address, number, secret, lan, code, body[47] == 1, now)

    def host(self, family, address, number, secret, lan, now):
        room = self.hosts.get(secret)
        if room is None:
            if len(self.rooms) >= self.max_rooms or not self.new_rooms.take(address[0], now):
                self.send(family, address, b"introNo", number, b"\2")
                return
            code = "".join(secrets.choice(LETTERS) for _ in range(6))
            while code in self.rooms:
                code = "".join(secrets.choice(LETTERS) for _ in range(6))
            room = self.rooms[code] = self.hosts[secret] = Room(code)
        room.number[family] = number
        room.address[family] = address
        if lan:
            room.lan = lan
        room.last = now
        self.send(family, address, b"introRoom", number, room.code.encode().ljust(8, b"\0"))

    def join(self, family, address, number, secret, lan, code, want_relay, now):
        room = self.rooms.get(code)
        if room is None:
            # guessing codes is pointless with 20 wrong ones a minute and a billion possible ones
            if self.wrong_codes.take(address[0], now):
                self.send(family, address, b"introNo", number, b"\1")
            return
        there = room.address.get(family)
        if there is None:
            return                  # the guest asks over IPv4 and IPv6, the other one will do
        guest_sees = [there]
        host_sees = [address]
        if there[0] == address[0] and room.lan and lan:
            guest_sees.append(room.lan)
            host_sees.append(lan)
        nothing = b"\0" * 8
        self.send(family, address, b"introPeer", number,
                  nothing + bytes([len(guest_sees)]) + b"".join(map(self.pack_address, guest_sees)))
        self.send(family, there, b"introPunch", room.number[family],
                  nothing + bytes([len(host_sees)]) + b"".join(map(self.pack_address, host_sees)))
        if want_relay:
            self.relay(family, address, number, secret, code, room, now)

    def relay(self, family, address, number, secret, code, room, now):
        key = (secret, code, family)
        relay = self.relays.get(key)
        if relay is None:
            sock = None
            taken = {r.port for r in self.relays.values() if r.sock.family == family}
            for port in self.relay_ports:
                if port in taken:
                    continue
                try:
                    sock = self.open(family, self.bind[family], port)
                    break
                except OSError:
                    continue
            if sock is None:
                self.send(family, address, b"introNo", number, b"\3")
                return
            relay = self.relays[key] = Relay(sock, now)
            self.selector.register(sock, selectors.EVENT_READ, relay)
        here = b"\1" + self.pack_address((None, relay.port))
        self.send(family, address, b"introPeer", number, relay.token["guest"] + here)
        self.send(family, room.address[family], b"introPunch", room.number[family], relay.token["host"] + here)

    def pass_on(self, relay, data, address, now):
        if data.startswith(b"\xff\xffintroPing\0"):
            token = data[12:20]
            for side in ("guest", "host"):
                if hmac.compare_digest(token, relay.token[side]):
                    relay.address[side] = address
            return
        if address == relay.address["guest"]:
            to = relay.address["host"]
        elif address == relay.address["host"]:
            to = relay.address["guest"]
        else:
            return
        if int(now) != relay.second:
            relay.second = int(now)
            relay.bytes = 0
        relay.bytes += len(data)
        if to is None or relay.bytes > self.relay_rate:
            return
        relay.last = now
        self.passed_on += len(data)
        try:
            relay.sock.sendto(data, to)
        except OSError:
            pass

    def clean(self, now):
        for secret, room in list(self.hosts.items()):
            if now - room.last > ROOM_SECONDS:
                del self.hosts[secret]
                del self.rooms[room.code]
        for key, relay in list(self.relays.items()):
            if now - relay.last > RELAY_IDLE_SECONDS:
                self.selector.unregister(relay.sock)
                relay.sock.close()
                del self.relays[key]

    def step(self, timeout=1.0):
        for event, _ in self.selector.select(timeout):
            sock, relay = event.fileobj, event.data
            for _ in range(64):         # then the others get their turn
                try:
                    data, address = sock.recvfrom(BIG)
                except (BlockingIOError, ConnectionError):
                    break
                except OSError:
                    break
                now = time.monotonic()
                if relay is None:
                    self.question(sock, data, address, now)
                else:
                    self.pass_on(relay, data, address, now)
        now = time.monotonic()
        if now >= self.next_clean:
            self.next_clean = now + 5
            self.clean(now)


def main():
    parser = argparse.ArgumentParser(description="Introduction server for Doom 3 multiplayer")
    parser.add_argument("--port", type=int, default=27670, help="UDP port for questions (default 27670)")
    parser.add_argument("--relay-ports", default="27700-27763", help="UDP ports for passing packets on, one per player "
                        "who needs it (default 27700-27763), or none")
    parser.add_argument("--relay-rate", type=int, default=400, help="most kilobytes per second for one player")
    parser.add_argument("--max-rooms", type=int, default=2000)
    parser.add_argument("--bind4", default="", help="IPv4 address to use, default all")
    parser.add_argument("--bind6", default="::", help="IPv6 address to use, default all")
    args = parser.parse_args()

    ports = []
    if args.relay_ports != "none":
        first, last = (args.relay_ports.split("-") + [args.relay_ports])[:2]
        ports = range(int(first), int(last) + 1)
    server = IntroServer(args.port, ports, args.max_rooms, args.relay_rate * 1000, args.bind4, args.bind6)
    print("introduction server on UDP port %d" % args.port, flush=True)
    shown = time.monotonic()
    try:
        while True:
            server.step()
            if time.monotonic() - shown >= 3600:
                shown = time.monotonic()
                # numbers only, never who
                print("%d games, %d relays, %.1f MB passed on" % (len(server.rooms), len(server.relays), server.passed_on / 1e6), flush=True)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
