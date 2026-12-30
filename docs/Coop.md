# Co-op: the campaign for two to four players

One player hosts, the others join. It is the campaign as it is: the same levels, monsters, scripts and cutscenes. A game
you play alone doesn't change.

## Playing

1. The host opens F10, Multiplayer, picks a difficulty and presses **Start from the Beginning**.
2. The host presses **Copy Invite** in the same menu and sends the invite to a friend.
3. The friend copies it, opens the same menu and presses **Join with the Copied Invite**.

All players need the same build and the same mods. How the connection finds its way through home routers is in
[Multiplayer.md](Multiplayer.md).

| | |
|---|---|
| PDAs, keys, videos, e-mails, objectives | whoever finds one finds it for everybody, also for players who join later |
| Weapons | whoever finds one finds it for everybody, with its first ammunition (`g_coopShareWeapons 0`: only the finder) |
| Health, armor, ammunition | only the player who picks it up |
| Cutscenes | everybody sees them; nobody can skip them. Players who are dead come back, players who are far away are brought to the first player afterwards |
| Death | press fire: you come back next to a living player with your weapons. If all are dead, at the last safe place. The level goes on |
| Doors that lock behind you | F10, **Bring Everybody Together** (`coopRegroup`) brings the others to you |
| Players among each other | walk through each other and can't hurt each other (`g_coopFriendlyFire 1`: they can) |
| Next level | the exit takes everybody along, each with their own things |
| Saving | the host's computer remembers the last level reached and what each player carried. **Continue** starts that level again. There are no saves in the middle of a level |
| Breaking props, spreading fire, drivable vehicles | off, because the other players wouldn't see them yet |
| Slow motion (Resurrection of Evil) | off, because all clocks have to agree |

Commands: `coop new`, `coop` (continue), `coop <map>`, `coopRegroup`. A dedicated server takes the same ones.
`coopDump [file]` writes down where everything is, for comparing two computers.

## How it works

Everything is in `neo/game_shared/Coop.*`, class `idCoop`. id's files only call it, marked `Code Modification - Co-op`.

**Neither single player nor multiplayer.** `gameLocal.isMultiplayer` stays false, so the campaign's code runs as it always
does, and `gameLocal.isCoop` is true. `isServer` and `isClient` say which side this is. New code that asks for
`isMultiplayer` has to decide which of the three it means.

**The server plays, the clients show.** Monsters, scripts, triggers and doors run on the server only. A client predicts its
own player, as in multiplayer, and gets everything else in snapshots: place, animation, what it is bound to, hidden or not.
`WriteEntity` and `ReadEntity` are the place to add something that is missing on the other side.

**What is not a state goes as a record.** Presses on a screen, music, fades, a new PDA: `NewRecord` / `EndRecord` on the
server, `ClientReadRecord` on the client. Records arrive in order and none is lost. A record with a key (the text on a
screen) replaces the older one, and who joins later gets the latest.

**"The player".** The campaign means one player when it says so. `GetLocalPlayer` gives the first one on a dedicated
server. What a script gives to "the player" goes through `idCoop::Share` to all.

**Snapshots have a limit.** An entity that doesn't fit waits for the next one (`SendsEntity`), and a client doesn't take a
missing entity for a removed one.

**Data from the network** is checked like in the rest of the game: numbers are clamped, entities are looked up by spawn id,
strings have a maximum. A client can only send its keys, its open PDA and the wish to regroup.

**Time.** A co-op game steps 60 times a second like multiplayer. The code compares times and never counts steps.
