# Relay

Sends live level, run and icon info to your streaming or recording app.

While the game is open, `http://127.0.0.1:7575` has everything as json, single values as plain text, and a websocket that updates live. Anything with a browser source can use it, and bots can connect to the websocket.

If your app can only read text, turn on files in the settings and every value gets written to its own text file.