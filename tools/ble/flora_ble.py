#!/usr/bin/env python3
"""Konfiguracja WiFi robota przez Bluetooth z komputera (hub/main/hub_ble.h).

    python3 -m venv ~/.flora-ble && ~/.flora-ble/bin/pip install bleak cryptography
    ~/.flora-ble/bin/python tools/ble/flora_ble.py robot1 info
    ~/.flora-ble/bin/python tools/ble/flora_ble.py robot1 scan
    ~/.flora-ble/bin/python tools/ble/flora_ble.py robot1 wifi "Nazwa sieci"

O kod parowania i haslo WiFi pyta, zeby nie zostaly w historii polecen.
Protokol: ESP-IDF protocomm, Security 2 (SRP6a 3072 bit, SHA-512, AES-256-GCM).
"""
import argparse
import asyncio
import getpass
import hashlib
import json
import os
import sys

UUID = "a3e1{:04x}-6f1d-4c0b-9b57-0f1e2d3c4b5a"
SESSION, INFO, SCAN, WIFI = (UUID.format(x) for x in (0xFF51, 0xFF61, 0xFF62, 0xFF63))
USER = "flora"

# RFC 5054, grupa 3072 bit
N = int("FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74"
        "020BBEA63B139B22514A08798E3404DDEF9519B3CD3A431B302B0A6DF25F1437"
        "4FE1356D6D51C245E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7ED"
        "EE386BFB5A899FA5AE9F24117C4B1FE649286651ECE45B3DC2007CB8A163BF05"
        "98DA48361C55D39A69163FA8FD24CF5F83655D23DCA3AD961C62F356208552BB"
        "9ED529077096966D670C354E4ABC9804F1746C08CA18217C32905E462E36CE3B"
        "E39E772C180E86039B2783A2EC07A28FB5C55DF06F4C52C9DE2BCBF695581718"
        "3995497CEA956AE515D2261898FA051015728E5A8AAAC42DAD33170D04507A33"
        "A85521ABDF1CBA64ECFB850458DBEF0A8AEA71575D060C7DB3970F85A6E1E4C7"
        "ABF5AE8CDB0933D71E8C94E04A25619DCEE3D2261AD2EE6BF12FFA06D98A0864"
        "D87602733EC86A64521F2B18177B200CBBE117577A615D6C770988C0BAD946E2"
        "08E24FA074E5AB3143DB5BFCE0FD108E4B82D120A93AD2CAFFFFFFFFFFFFFFFF", 16)
G = 5
NLEN = 384


def sha(*parts):
    return hashlib.sha512(b"".join(parts)).digest()


def num(b):
    return int.from_bytes(b, "big")


def raw(n):
    return n.to_bytes((n.bit_length() + 7) // 8, "big")


class Srp:
    def __init__(self, user, password, a=None):
        self.user, self.password = user.encode(), password.encode()
        while True:
            self.a = a or num(os.urandom(32)) | 1 << 255
            self.A = pow(G, self.a, N)
            if a or len(raw(self.A)) == NLEN:   # zero na poczatku psuje dowod
                break

    def proof(self, salt, server_pub):
        B = num(server_pub)
        if B % N == 0:
            raise RuntimeError("robot przyslal zly klucz")
        k = num(sha(N.to_bytes(NLEN, "big"), G.to_bytes(NLEN, "big")))
        u = num(sha(self.A.to_bytes(NLEN, "big"), B.to_bytes(NLEN, "big")))
        x = num(sha(salt, sha(self.user + b":" + self.password)))
        self.key = sha(raw(pow(B - k * pow(G, x, N), self.a + u * x, N)))
        ng = bytes(p ^ q for p, q in zip(sha(raw(N)), sha(G.to_bytes(NLEN, "big"))))
        self.m = sha(ng, sha(self.user), salt, raw(self.A), raw(B), self.key)
        return self.m

    def check(self, server_proof):
        return server_proof == sha(raw(self.A), self.m, self.key)


# ---- protobuf: tylko pola liczbowe i bajtowe ----

def varint(n):
    out = b""
    while n > 127:
        out, n = out + bytes([n & 127 | 128]), n >> 7
    return out + bytes([n])


def field(no, value):
    if isinstance(value, int):
        return varint(no << 3) + varint(value) if value else b""
    return varint(no << 3 | 2) + varint(len(value)) + value


def parse(data):
    out, i = {}, 0

    def read():
        nonlocal i
        n = shift = 0
        while True:
            b = data[i]
            i += 1
            n |= (b & 127) << shift
            shift += 7
            if b < 128:
                return n
    while i < len(data):
        tag = read()
        value = read()
        if tag & 7 == 2:
            value, i = data[i:i + value], i + value
        out[tag >> 3] = value
    return out


def session_msg(kind, no, payload):
    return field(2, 2) + field(12, field(1, kind) + field(no, payload))


def session_reply(data, no):
    msg = parse(parse(data).get(12, b"")).get(no)
    if msg is None or parse(msg).get(1, 0) != 0:
        raise RuntimeError("robot odrzucil parowanie - sprawdz kod")
    return parse(msg)


class Robot:
    def __init__(self, client):
        self.client = client

    async def raw(self, uuid, data):
        await self.client.write_gatt_char(uuid, data, response=True)
        return bytes(await self.client.read_gatt_char(uuid))

    async def pair(self, pop):
        from cryptography.hazmat.primitives.ciphers.aead import AESGCM
        srp = Srp(USER, pop)
        r = session_reply(await self.raw(SESSION, session_msg(
            0, 20, field(1, USER.encode()) + field(2, raw(srp.A)))), 21)
        try:
            r = session_reply(await self.raw(SESSION, session_msg(
                2, 22, field(1, srp.proof(r[3], r[2])))), 23)
        except Exception as e:
            raise RuntimeError(f"parowanie nieudane, pewnie zly kod ({e})") from e
        if not srp.check(r[2]):
            raise RuntimeError("to nie jest ten robot: zly dowod")
        self.aes, self.nonce = AESGCM(srp.key[:32]), r[3]

    def _next(self):
        n = self.nonce
        self.nonce = n[:8] + (num(n[8:]) + 1).to_bytes(4, "big")
        return n

    async def ask(self, uuid, text):
        r = await self.raw(uuid, self.aes.encrypt(self._next(), text.encode(), None))
        return json.loads(self.aes.decrypt(self._next(), r, None))


async def scan(robot):
    await robot.ask(SCAN, "start")
    aps, pos = [], 0
    for _ in range(60):
        r = await robot.ask(SCAN, str(pos))
        if r["state"] == "err":
            raise RuntimeError("skan sie nie udal")
        if r["state"] == "busy":
            await asyncio.sleep(0.5)
            continue
        aps += r["aps"]
        pos = r["next"]
        if pos < 0:
            return aps
    raise RuntimeError("skan trwa za dlugo")


async def join(robot, ssid, password):
    r = await robot.ask(WIFI, f"{ssid}\n{password}")
    if "err" in r:
        raise RuntimeError({"arg": "zla nazwa albo haslo (8-64 znaki)"}.get(r["err"], r["err"]))
    for _ in range(90):
        await asyncio.sleep(1)
        r = await robot.ask(INFO, "?")
        print(f"  {r['join']:7} wifi={r['wifi']} serwer={r['server']} {r['ssid']}")
        if r["join"] == "failed":
            raise RuntimeError({"auth": "zle haslo", "no_ap": "nie widac tej sieci"}.get(r["fail"], r["fail"]))
        if r["join"] == "ok" and r["server"]:
            return
    raise RuntimeError("WiFi moze dzialac, ale robot nie polaczyl sie z serwerem")


async def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("robot", help="numer seryjny, np. robot1")
    p.add_argument("cmd", choices=["info", "scan", "wifi"])
    p.add_argument("ssid", nargs="?")
    a = p.parse_args()
    if (a.cmd == "wifi") != bool(a.ssid):
        p.error("nazwe sieci podaj tylko przy 'wifi'")
    import bleak
    pop = getpass.getpass("Kod parowania: ").strip()
    password = getpass.getpass(f"Haslo do {a.ssid}: ") if a.ssid else ""

    print("Szukam robota...")
    dev = await bleak.BleakScanner.find_device_by_filter(
        lambda d, adv: a.robot in (adv.local_name, d.name), timeout=20)
    if not dev:
        raise RuntimeError("nie widac robota - Bluetooth wlacza sie bez WiFi albo po cmd/ble on")
    async with bleak.BleakClient(dev) as client:
        robot = Robot(client)
        await robot.pair(pop)
        print("Sparowano.")
        if a.cmd == "info":
            print(json.dumps(await robot.ask(INFO, "?"), indent=2))
        elif a.cmd == "scan":
            for ap in await scan(robot):
                print(f"  {ap['rssi']:4} dBm  {ap['ssid']}{'' if ap['ok'] else '  (nieobslugiwana)'}")
        else:
            await join(robot, a.ssid, password)
            print("Gotowe, robot jest na serwerze.")


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except (RuntimeError, OSError) as e:
        sys.exit(f"Blad: {e}")
