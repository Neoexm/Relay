# relay

geode mod that sends live gd info to whatever you stream or record with.

## using it

while the game is open there's a server on `http://127.0.0.1:7575`.

- `/state` is everything as json
- `/state/level.name` is one value as plain text, any path from the json works
- `/ws` is a websocket, it sends the full state when you connect and then changes and events as they happen
- `/events` is the same thing as server sent events
- `/icon/cube.png` is your cube, also ship, ball, ufo, wave, robot, spider, swing, jetpack and current

obs, streamlabs, xsplit, vmix, meld or anything else with a browser source can load your own page that reads from `/ws`. bots like streamer.bot or sammi can connect to `/ws` straight away.

if your app only does text, turn on files in the settings. every value gets its own file, like `level.name.txt` or `run.percent.txt`, and your icons get saved as pngs next to them.

## messages

websocket messages look like `{"type": "update", "data": {"run.percent": 45}}`, on `/events` the type is the event name.

- `state` everything, sent once when you connect
- `update` only what changed, the keys are paths into the state
- `level-enter` and `level-exit`
- `attempt` when a new attempt starts
- `death` and `complete`, with where the run started and ended
- `new-best`
- `noclip-death` every time noclip saves you

## what's in it

- `game` version, geode version, scene, fps
- `player` name, ids, stars, moons, diamonds, coins, demons and the rest of your stats
- `icons` icon ids for every gamemode, colours, glow, trail, death effect
- `level` id, name, author, difficulty, stars, length, song, best, practice best, attempts, jumps, completions and more
- `run` the current attempt, percent, time, practice, startpos, gamemode, speed, jumps, clicks, cps and max cps
- `startpos` which one you're on, how many there are and where they are
- `noclip` deaths, accuracy and where you'd have died first. it's all empty until noclip has actually saved you, so nothing shows when it's off
- `session` attempts, deaths, best and longest run since the game opened
- `runs` your best run from every place you've started from, saved between restarts, and your latest runs

## building

needs the geode sdk and cli, then `geode build`.

the icon is webhook from [lucide](https://lucide.dev), isc license.
