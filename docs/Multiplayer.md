# Multiplayer

What we changed in Doom 3's multiplayer: how players reach a game, and how the others move on the screen. The warning at the top
of the [README](../README.md) still counts: play with people you trust.

## Joining a friend's game
The host starts a game as always, then opens the settings (F10), **Multiplayer**, and presses **Copy Invite**. The friend copies
the line they are sent and presses **Join with the Copied Invite**. In the console: `invite` and `join <invite, code or address>`.

An invite looks like `D3-...`. It holds the host's internet addresses and port, so give it only to people who may know them. No
server is asked, the game only talks to the router and to the other player.

| Host's connection | What happens | Switch |
|---|---|---|
| Same home | joins by the address in the home network | |
| Router with UPnP | the game asks for UDP port 27666 while it hosts and gives it back when it stops | `net_portMapping 0` |
| IPv6 | joins over IPv6. Routers that block it are asked for an opening | `net_ipv6 0` |
| Neither (closed router, many mobile networks) | needs an introduction server, see below | `net_introServer` |

The **introduction server** ([tools/introserver](../tools/introserver/README.md)) is a small program that someone has to run on the
internet. It tells two games each other's address so that both routers let them in, and passes the packets on where even that
fails. `net_introServer` is empty by default: then the game contacts none. With one set, the host gets a code of six letters.

## Movement
The server sends the places of the players about 30 times a second (`net_serverSnapshotDelay 32`, was 50, about half as much more
traffic for the host).

- `net_clientInterpolate 1`: other players are drawn a moment in the past, between two places the server sent, instead of guessing
  where they go. The moment follows the connection, usually 50 to 120 ms. 0 = Doom 3's guessing.
- `si_rewind 250` (server): a shot is checked against the place where the shooter saw the other player, at most this many ms ago.
  0 = the original rule, and players are guessed again, because one had to aim ahead otherwise. The price: one can be hit just
  after stepping behind a corner. The "Original Doom 3" setting switches this off.
- The small graph at the lower left is Doom 3's own: yellow means the connection runs behind the server. `net_clientLagOMeter 0`
  hides it.
- `net_showSmoothing 1` prints what happens to the console.

Multiplayer stays at 60 game steps a second. A step now is exactly 16 ms long as the network code counts it. Before, the server's
clock ran 4 % ahead of the clients', and blood and sounds came later the longer a game lasted.

## For programmers
- `sys/net_address.*`: addresses as text, public or not. `sys/posix/posix_net.cpp`, `sys/win32/win_net.cpp`: one socket for each of
  IPv4 and IPv6 on the same port.
- `framework/async/RouterPort.*`: asks the router, on its own thread. `framework/async/Introduction.*`: invites and codes.
- `game_shared/NetSmooth.*`: `idNetTrack` holds the places of one object, `idNetView` finds the moment to draw,
  `idNetRewind` puts players back for a shot.
- Everything that comes from the network is untrusted. Reads past the end of a message return -1: check numbers before they become
  an index or the end of a loop.
