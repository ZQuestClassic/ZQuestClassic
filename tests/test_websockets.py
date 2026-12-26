# Tests ZScript websockets, against a server that this runs.
#
# To run:
#
#   uv run pytest tests/test_websockets.py

import asyncio
import socket
import sys
import threading
import time

from pathlib import Path

from aiohttp import web

from common import ZCTestCase, main

root_dir = Path(__file__).resolve().parents[1]
sys.path.append(str(root_dir / 'scripts'))

from lib import script_quest

BURST_COUNT = 20000

# SERVER and SILENT_SERVER are replaced by the address of each.
COMMON = """
websocket connect(char32[] url)
{
    websocket ws = new websocket(url);
    while (ws->State == WEBSOCKET_STATE_CONNECTING)
        Waitframe();
    return ws;
}

void waitForMessage(websocket ws)
{
    while (!ws->HasMessage && ws->State == WEBSOCKET_STATE_OPEN)
        Waitframe();
}

void printError(websocket ws)
{
    char32 error[1];
    ws->GetError(error);
    printf("%l %s\\n", ws->State, error);
}
"""


class Server:
    """Echoes messages, or does what the path says. The silent server never
    answers."""

    def __init__(self):
        self.received = []
        self.load_times = []
        # Never accepts, but the OS still completes the connection.
        self.silent = socket.create_server(('127.0.0.1', 0))
        self.silent_port = self.silent.getsockname()[1]
        self.loop = asyncio.new_event_loop()
        self.loop.run_until_complete(self._start())
        self.thread = threading.Thread(target=self.loop.run_forever, daemon=True)
        self.thread.start()

    async def _start(self):
        app = web.Application()
        app.router.add_get('/{path}', self._handle)
        runner = web.AppRunner(app)
        await runner.setup()
        site = web.TCPSite(runner, '127.0.0.1', 0)
        await site.start()
        self.port = runner.addresses[0][1]

    async def _handle(self, request):
        ws = web.WebSocketResponse()
        await ws.prepare(request)
        path = request.match_info['path']
        if path == 'burst':
            for i in range(BURST_COUNT):
                await ws.send_str(str(i))
        elif path == 'count':
            self.load_times.append(time.monotonic())
            await ws.send_str(str(len(self.load_times)))
        elif path == 'kick':
            await ws.close(code=4001, message=b'kicked')
        async for message in ws:
            self.received.append(message.data)
            if isinstance(message.data, bytes):
                await ws.send_bytes(message.data)
            else:
                await ws.send_str(message.data)
        return ws

    def stop(self):
        self.loop.call_soon_threadsafe(self.loop.stop)
        self.thread.join(10)
        self.silent.close()


class TestWebsockets(ZCTestCase):
    def setUp(self):
        self.maxDiff = None
        self.server = Server()
        self.addCleanup(self.server.stop)

    def run_test(self, body: str) -> list[str]:
        script = f'{COMMON}\ngeneric script Test\n{{\nvoid run()\n{{\n{body}\n}}\n}}\n'
        script = script.replace(
            'SILENT_SERVER', f'ws://127.0.0.1:{self.server.silent_port}'
        )
        script = script.replace('SERVER', f'ws://127.0.0.1:{self.server.port}')
        return script_quest.run_script(self._testMethodName, script)

    def test_messages(self):
        lines = self.run_test("""
            websocket ws = connect("SERVER/echo");
            ws->Send("hello");
            waitForMessage(ws);
            char32 text[] = ws->Receive();
            printf("%l %s\\n", ws->MessageType, text);

            int bytes[] = {1, 0, 200};
            ws->Send(bytes, WEBSOCKET_MESSAGE_TYPE_BINARY);
            waitForMessage(ws);
            untyped echo[] = ws->Receive();
            printf("%l %d: %d %d %d\\n", ws->MessageType, SizeOfArray(echo), echo[0], echo[1], echo[2]);
            // What was received can be sent back as it is.
            ws->Send(echo, WEBSOCKET_MESSAGE_TYPE_BINARY);
            waitForMessage(ws);
            Game->Exit();
        """)
        self.assertEqual(lines, ['1 hello', '2 3: 1 0 200'])
        self.assertEqual(
            self.server.received, ['hello', b'\x01\x00\xc8', b'\x01\x00\xc8']
        )

    def test_many_messages(self):
        lines = self.run_test(f"""
            websocket ws = connect("SERVER/burst");
            int wrong;
            for (int i = 0; i < {BURST_COUNT}; i++)
            {{
                waitForMessage(ws);
                if (atoi(ws->Receive()) != i)
                    wrong += 1;
            }}
            printf("wrong: %d\\n", wrong);
            Game->Exit();
        """)
        self.assertEqual(lines, ['wrong: 0'])

    def test_message_outlives_websocket(self):
        lines = self.run_test("""
            websocket ws = connect("SERVER/echo");
            ws->Send("hello");
            waitForMessage(ws);
            char32 text[] = ws->Receive();
            ws = NULL;
            Waitframes(10);
            char32 other[] = "something else";
            printf("%s\\n", text);
            Game->Exit();
        """)
        self.assertEqual(lines, ['hello'])

    def test_errors(self):
        lines = self.run_test("""
            printError(connect("http://127.0.0.1"));
            websocket ws = connect("SERVER/kick");
            while (ws->State != WEBSOCKET_STATE_CLOSED)
                Waitframe();
            printError(ws);
            // Nothing is logged when a closed websocket is deleted.
            ws = NULL;
            Waitframe();
            Game->Exit();
        """)
        self.assertEqual(
            lines,
            [
                '3 Invalid url: must start with ws:// or wss://',
                '3 close code: 4001 (Unknown), close reason: kicked',
            ],
        )

    def test_too_many(self):
        # The last one is NULL. It must not look like it is still connecting, or connect() would
        # never return.
        lines = self.run_test("""
            websocket ws[4];
            for (int i = 0; i < 4; i++)
                ws[i] = connect("SERVER/echo");
            printf("%d %l\\n", ws[2] == NULL, ws[2]->State);
            printf("%d %l\\n", ws[3] == NULL, ws[3]->State);
            Game->Exit();
        """)
        invalid = 'websocket::State | Invalid websocket using UID = 0'
        self.assertEqual(
            lines,
            [
                'new websocket() | Failed to create websocket: 3 already in use, no more can be allocated',
                invalid,
                '0 1',
                invalid,
                '1 3',
            ],
        )

    def test_close(self):
        lines = self.run_test("""
            websocket ws = connect("SERVER/echo");
            ws->Send("hello");
            waitForMessage(ws);
            ws->Close();
            printf("%d %s\\n", ws->State != WEBSOCKET_STATE_OPEN, ws->Receive());
            while (ws->State != WEBSOCKET_STATE_CLOSED)
                Waitframe();
            printf("closed\\n");
            Game->Exit();
        """)
        self.assertEqual(lines, ['1 hello', 'closed'])

    def test_reload_while_connecting(self):
        # A reload used to wait for the connection to fail, which takes 5 seconds, or for good
        # if it opened.
        self.run_test("""
            // The server says how many times the game has loaded.
            websocket counter = connect("SERVER/count");
            waitForMessage(counter);
            if (atoi(counter->Receive()) == 3)
                Game->Exit();

            websocket ws = new websocket("SILENT_SERVER");
            Waitframes(100);
            Game->Reload();
            Waitframe();
        """)
        self.assertEqual(len(self.server.load_times), 3)
        self.assertLess(self.server.load_times[-1] - self.server.load_times[0], 4)


if __name__ == '__main__':
    main()
