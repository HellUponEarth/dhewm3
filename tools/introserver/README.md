# Introduction server
Helps players find each other whose home routers open no port by themselves. **Nobody needs it to play**: over IPv6, on a
home network and behind a router with UPnP the game connects without it, and by default the game contacts no server.

## What it does
1. The host's game asks it for a code of six letters.
2. A friend enters the code. The server tells both games the other's address, both send at the same moment, and both
   routers let the packets in because they look like answers.
3. With some routers and mobile networks this can't work. Then the server passes the game's packets on, if allowed.

It runs no game, stores nothing on disk and prints numbers only. The operator could see players' internet addresses
and, for games that are passed on, the packets, which Doom 3 doesn't encrypt.

## Running it
A small rented server with a public address and Python 3.8 or newer is enough:

    python3 introserver.py

Open UDP 27670 and 27700-27763 in its firewall. `--relay-ports none` turns passing on off, `--relay-rate` limits it
(400 KB/s per player). `--help` lists the rest. Traffic is a few hundred bytes a minute per game, and for each player
whose packets are passed on twice what the player receives and sends.

In the game, host and friends set `net_introServer` to the server's name or address, or the makers of a release put it
in as the default. Players have to be told which server the game talks to.
