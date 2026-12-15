# Solution

1.  Connect to the game in your browser using the provided link.
2.  Open the browser's Developer Tools and select the **Network** tab.
    Since the game runs in the browser, the browser will download the
    game ZIP file.
3.  Download the game ZIP file from the Network tab.
4.  Locate the `script.rpyc` file. Decompile it to inspect and
    reverse-engineer the game's code.
5.  By playing the game, determine that you need a nonce provided by the
    netcat (NC) server.
6.  Obtain the nonce, play the game, and submit the received nonce as
    required.
7.  By analyzing the game and the NC server interaction, determine that
    the server expects a Base64-encoded save file from your game.
8.  The save file must be in a specific state for the submission to be
    accepted.
9.  Play the game until you reach the required state and save your
    progress. Open the save file with a save editor, modify it, and load
    the edited save back into the game. This should unlock the **Secret
    Ending**, indicating that you have successfully completed the
    challenge. Download the save file containing that successful state,
    encode it in Base64 if required, and submit it to the NC server.

## Note

It is possible to create the required save file manually without playing
through the game by analyzing its code. However, playing the game is
more enjoyable, and you will still need to understand the code and the
expected save-file state.
