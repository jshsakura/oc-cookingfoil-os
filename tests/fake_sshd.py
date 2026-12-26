#!/usr/bin/env python3
"""A small SSH server for tests/shell_test.c. Needs asyncssh; exits with 77 without it.

It listens on a free port of this machine only and prints "port N". One account works:
any name with the password "demo-pass". The shell it gives says which terminal it was
asked for, then answers every line with "you said: <line>" until "exit".

Logging in as "rekey" makes it come back on the same port with a new host key, which is
what a changed host looks like to a client.
"""
import asyncio
import sys

try:
    import asyncssh
except ImportError:
    sys.exit(77)

rekey = None


class Server(asyncssh.SSHServer):
    def begin_auth(self, username):
        return True

    def password_auth_supported(self):
        return True

    def validate_password(self, username, password):
        if password == "demo-pass" and username == "rekey":
            rekey.set()
        return password == "demo-pass"


async def shell(process):
    width, height = process.term_size[:2]
    process.stdout.write(f"term={process.term_type} {width}x{height}\r\nready$ ")
    while True:
        try:
            line = await process.stdin.readline()
        except asyncssh.TerminalSizeChanged as change:
            process.stdout.write(f"size {change.width}x{change.height}\r\n")
            continue
        except asyncssh.BreakReceived:
            break
        line = line.rstrip("\r\n")
        if not line or line == "exit":
            break
        process.stdout.write(f"you said: {line}\r\nready$ ")
    process.exit(0)


async def listen(port):
    # ECDSA, because the board's SSH library has no Ed25519.
    key = asyncssh.generate_private_key("ecdsa-sha2-nistp256")
    return await asyncssh.listen("127.0.0.1", port, server_factory=Server, server_host_keys=[key],
                                 process_factory=shell, reuse_address=True)


async def main():
    global rekey
    rekey = asyncio.Event()
    server = await listen(0)
    port = server.get_port()
    print(f"port {port}", flush=True)
    while True:
        await rekey.wait()
        rekey.clear()
        server.close()
        await asyncio.sleep(0.3)
        server = await listen(port)
        print("rekeyed", flush=True)


try:
    asyncio.run(main())
except KeyboardInterrupt:
    pass
