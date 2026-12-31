# The link to DarkRadiant

Our [DarkRadiant](https://github.com/helluponearth/darkradiant) starts dhewm3 for two jobs. Both use a TCP
connection on this computer only (127.0.0.1), and a normally started game opens no port.

| Job | Command line | Code |
|---|---|---|
| Build and Play: compile and start the map, follow the editor's camera | `+set com_automation 1`, port `com_automationPort` (3879) | `neo/framework/Automation.cpp` |
| Effect preview: draw particle effects for the particle editor | `+set com_effectPreview <port>` | `neo/framework/EffectPreview.cpp` |

## Messages

The frame is the one of The Dark Mod: `TDM[`, the length (4 bytes, little endian), `]   `, the message, `   (`, the
length again, `)TDM`. A message starts with

    seqno 5
    message "effect"
    content:

and the reply with `response 5`, followed by a line break and its content.

## The effect preview

The editor doesn't imitate the engine's smoke and fire, the engine draws it. A second dhewm3 runs with a hidden
window, puts the effect into a small tiled room and sends every picture to the editor. A change to
the renderer is therefore in the editor as soon as the engine is built.

Content of the message "effect", one item per line:

    size 640 480              pixels, 16 to 2048
    time 1500                 msec since the start of the effect
    origin -160 0 60          the view
    forward 1 0 -0.1
    up 0.1 0 1
    fov 60                    horizontal, degrees
    axis 1 0 0 0 1 0 0 0 1    rotation of the effect
    text
    { ... }                   the effect as in a .prt file, with its braces

The reply is `picture 640 480`, a line break and the pixels: RGB, one byte each, bottom row first. If the effect
can't be drawn, the reply starts with `ERROR:`.

- The editor owns the clock. The same time again leaves the smoke still, and a time in the past or far ahead
  simulates the smoke's last seconds first.
- The program saves no settings, writes its own log (`effectpreview-log.txt`), makes no sound, and refuses every other
  message.
- It quits 3 seconds after the editor disconnects, or after a minute if none connects.

To look at a fault without the editor: start `dhewm3 +set com_effectPreview 20000` and send a message.

In DarkRadiant, `plugins/dm.gameconnection/EnginePreview.cpp` starts the engine and asks for the pictures, and
`libs/wxutil/preview/ParticlePreview.cpp` shows them.
