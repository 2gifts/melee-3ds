"""Fake Slippi matchmaking service for local tests (never talks to Slippi).

Speaks the protocol of matchmaking.slippi.gg as Slippi 3.7.0 uses it: JSON
text messages over a WebSocket, with TLS when given a certificate, plus a STUN
responder on two UDP ports (--port and --port + 1). Two Direct tickets pair
when each searches for the other's connect code; the first gets port 1 and
isHost (configurable).

    python tools/slippi/fake_mm.py [--port 43113] [--cert C.pem --key K.pem] [--second-is-host]
        [--error TEXT] [--min-version X.Y.Z] [--delay-first-ms N] [--drop-after-join N]
        [--status-every S] [--host 0.0.0.0]
"""
import argparse
import asyncio
import base64
import hashlib
import json
import ssl
import struct
import time

COOKIE = 0x2112A442
CHAT = ['ggs', 'one more', 'brb', 'good luck', 'well played', 'that was fun', 'thanks', 'too good', 'sorry', 'my b', 'lol',
        'wow', 'gotta go', 'one sec', "let's play again later", 'bad connection']
T0 = time.monotonic()


def log(text):
    print(f'[{time.monotonic() - T0:8.3f}] mm: {text}', flush=True)


class Stun(asyncio.DatagramProtocol):
    def connection_made(self, transport):
        self.transport = transport

    def datagram_received(self, data, addr):
        if len(data) < 20 or data[:2] != b'\0\1' or struct.unpack('>I', data[4:8])[0] != COOKIE:
            return
        ip = struct.unpack('>I', bytes(map(int, addr[0].split('.'))))[0]
        body = struct.pack('>HHBBHI', 0x20, 8, 0, 1, addr[1] ^ (COOKIE >> 16), ip ^ COOKIE)
        self.transport.sendto(struct.pack('>HHI', 0x0101, len(body), COOKIE) + data[8:20] + body, addr)
        log(f'stun: {addr[0]}:{addr[1]}')


def code_text(raw):
    """The search code: full-width Shift-JIS (or ASCII) bytes to plain text."""
    text = bytes(raw).decode('shift_jis', 'replace')
    return ''.join(chr(ord(c) - 0xFEE0) if '\uff01' <= c <= '\uff5e' else c for c in text)


class Client:
    def __init__(self, server, reader, writer):
        self.server, self.reader, self.writer = server, reader, writer

    def frame(self, opcode, payload):
        head = bytes([0x80 | opcode]) + (bytes([len(payload)]) if len(payload) < 126 else struct.pack('>BH', 126, len(payload)))
        self.writer.write(head + payload)

    def send(self, message):
        self.frame(1, json.dumps(message, separators=(',', ':')).encode())
        log(f'-> {message["type"]}')

    async def receive(self):
        while True:
            a, b = await self.reader.readexactly(2)
            assert b & 0x80, 'a client must mask'
            n = b & 127
            if n == 126:
                n = struct.unpack('>H', await self.reader.readexactly(2))[0]
            mask = await self.reader.readexactly(4)
            data = bytes(c ^ mask[i & 3] for i, c in enumerate(await self.reader.readexactly(n)))
            if a & 15 == 8:
                return None
            if a & 15 == 1:
                return json.loads(data)

    async def run(self):
        head = (await self.reader.readuntil(b'\r\n\r\n')).decode()
        fields = dict(line.split(': ', 1) for line in head.split('\r\n')[1:] if ': ' in line)
        if not head.startswith('GET /v1/queue ') or fields.get('Upgrade') != 'websocket':
            self.writer.write(b'HTTP/1.1 404 Not Found\r\n\r\n')
            return
        digest = hashlib.sha1((fields['Sec-WebSocket-Key'] + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').encode()).digest()
        self.writer.write(b'HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                          b'Sec-WebSocket-Accept: ' + base64.b64encode(digest) + b'\r\n\r\n')
        while True:
            message = await self.receive()
            if message is None:
                return
            kind = message.get('type')
            if kind == 'join':
                self.server.join(self, message)
            elif kind == 'resume':
                self.server.resume(self, message)
            else:
                log(f'<- {kind}')
                if kind == 'cancel':
                    self.server.forget(self)


class Server:
    def __init__(self, args):
        self.args, self.tickets, self.count, self.matches, self.drops = args, {}, 0, 0, args.drop_after_join

    def forget(self, client):
        for t in [t for t in self.tickets.values() if t['client'] is client]:
            del self.tickets[t['id']]

    def join(self, client, m):
        user, search = m['user'], m['search']
        shown = json.loads(json.dumps(m))
        shown['user']['playKey'] = f'<{len(user["playKey"])} chars, not logged>'
        log(f'<- join {json.dumps(shown)}')
        error = self.args.error
        for key in ('uid', 'playKey', 'connectCode', 'displayName'):
            if not user.get(key):
                error = f'Malformed join: {key} (fake server)'
        if search['mode'] != 2 or not isinstance(m['port'], int) or m['natType'] not in ('cone', 'symmetric', 'unknown'):
            error = 'Malformed join (fake server)'
        version = tuple(map(int, m['appVersion'].split('.')))
        if self.args.min_version and version < tuple(map(int, self.args.min_version.split('.'))):
            error = 'Your client is out of date (fake server)'
        if error:
            client.send({'type': 'error', 'error': error, 'latestVersion': '3.7.0'})
            return
        self.count += 1
        ticket = {'id': f'ticket-{self.count}', 'token': f'token-{self.count}', 'client': client, 'join': m,
                  'code': user['connectCode'], 'search': code_text(search['connectCode']),
                  'ip': client.writer.get_extra_info('peername')[0], 'at': time.monotonic()}
        client.send({'type': 'joined', 'ticketId': ticket['id'], 'token': ticket['token']})
        self.tickets[ticket['id']] = ticket
        log(f'{ticket["code"]} looks for {ticket["search"]}')
        self.pair_or_drop(ticket)

    def resume(self, client, m):
        ticket = self.tickets.get(m['ticketId'])
        log(f'<- resume {m["ticketId"]}: {"known" if ticket else "unknown"}')
        if not ticket or ticket['token'] != m['token']:
            client.send({'type': 'error', 'error': 'Unknown ticket (fake server)'})
            return
        ticket['client'] = client
        client.send({'type': 'joined', 'ticketId': ticket['id'], 'token': ticket['token']})
        self.pair_or_drop(ticket)

    def pair_or_drop(self, ticket):
        if self.drops:
            self.drops -= 1
            log('dropping the connection')
            asyncio.get_running_loop().call_later(.2, ticket['client'].writer.transport.abort)
            ticket['client'] = None   # queued, but not matched until it resumes
            return
        for other in self.tickets.values():
            if other['client'] and other['code'] == ticket['search'] and other['search'] == ticket['code']:
                self.match(other, ticket)
                return

    def match(self, first, second):
        p1, p2 = (second, first) if self.args.second_is_host else (first, second)
        self.matches += 1
        match_id = f'mode.direct-fake-{self.matches}'
        for side, me in enumerate((p1, p2)):
            players = [{'uid': t['join']['user']['uid'], 'displayName': t['join']['user']['displayName'], 'connectCode': t['code'],
                        'port': i + 1, 'isLocalPlayer': t is me, 'isBot': False, 'chatMessages': CHAT,
                        'ipAddress': f'{t["ip"]}:{t["join"]["port"]}', 'ipAddressLan': t['join']['ipAddressLan']}
                       for i, t in enumerate((p1, p2))]
            message = {'type': 'match', 'matchId': match_id, 'isHost': side == 0, 'players': players, 'stages': [2, 3, 8, 28, 31, 32]}
            delay = self.args.delay_first_ms / 1000 if me is first else 0
            asyncio.get_running_loop().call_later(delay, me['client'].send, message)
        log(f'MATCHED {p1["code"]} (port 1, host) vs {p2["code"]} (port 2), {match_id}')
        del self.tickets[first['id']], self.tickets[second['id']]

    async def status(self):
        while True:
            await asyncio.sleep(self.args.status_every)
            for t in [t for t in self.tickets.values() if t['client']]:
                t['client'].send({'type': 'status', 'secondsInQueue': int(time.monotonic() - t['at'])})

    async def serve(self, reader, writer):
        client = Client(self, reader, writer)
        log(f'connection from {writer.get_extra_info("peername")[:2]}')
        try:
            await client.run()
        except (asyncio.IncompleteReadError, ConnectionError, ssl.SSLError) as e:
            log(f'connection lost: {type(e).__name__}')
        writer.close()


async def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--host', default='0.0.0.0')
    ap.add_argument('--port', type=int, default=43113)
    ap.add_argument('--cert')
    ap.add_argument('--key')
    ap.add_argument('--second-is-host', action='store_true')
    ap.add_argument('--error')
    ap.add_argument('--min-version')
    ap.add_argument('--delay-first-ms', type=int, default=0)
    ap.add_argument('--drop-after-join', type=int, default=0, help='cut this many connections right after joined')
    ap.add_argument('--status-every', type=float, default=2)
    args = ap.parse_args()
    context = None
    if args.cert:
        context = ssl.create_default_context(ssl.Purpose.CLIENT_AUTH)
        context.load_cert_chain(args.cert, args.key)
    server = Server(args)
    loop = asyncio.get_running_loop()
    for port in (args.port, args.port + 1):
        await loop.create_datagram_endpoint(Stun, local_addr=(args.host, port))
    listener = await asyncio.start_server(server.serve, args.host, args.port, ssl=context)
    log(f'fake Slippi matchmaking on {"wss" if context else "ws"}://{args.host}:{args.port}/v1/queue, STUN on UDP {args.port} and {args.port + 1}')
    async with listener:
        await server.status()


if __name__ == '__main__':
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
