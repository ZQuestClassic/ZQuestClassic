Websockets
==========

A script can use a :ref:`websocket<classes_websocket>` to exchange messages with a
server while the game runs.

Things to know:

- Connecting takes a while, and can fail. Check ``State`` every frame, and use
  ``GetError`` to find out what went wrong.
- Text messages must be UTF-8. In a binary message, each element of the array is a
  number from 0 to 255.
- Up to 3 websockets can exist at once.
- A websocket closes when you call ``Close``, or when no variable refers to it
  anymore. To keep one open for the whole game, keep it in a global variable, or in
  a passive generic script that never ends.
- Passive generic scripts don't run in :ref:`frozen script mode<frozen_scripts>`,
  such as during the Hero's ``onDeath`` script. Messages still arrive, and wait to
  be received. If a frozen script needs them, keep the websocket in a global
  variable and call ``Receive`` from that script too.

To test on your own computer you need a server. This one is written in Python, and
sends back every message it gets. Save it as ``server.py``, install the package it
uses with ``pip install websockets``, and run it with ``python server.py``. Then
connect to ``ws://localhost:8765``.

.. code-block:: python

   import asyncio
   from websockets.asyncio.server import serve

   async def handler(websocket):
       async for message in websocket:
           await websocket.send(message)

   async def main():
       async with serve(handler, 'localhost', 8765) as server:
           await server.serve_forever()

   asyncio.run(main())

This script connects to a public server that does the same:

.. only:: html

   .. zscript::
      :url: https://raw.githubusercontent.com/ZQuestClassic/ZQuestClassic/refs/heads/main/tests/scripts/misc/websocket.zs

.. only:: not html

   .. literalinclude :: /../../tests/scripts/misc/websocket.zs
