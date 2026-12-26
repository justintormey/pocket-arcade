# game-loading Specification

## Purpose
Loading a Game Boy game file from the phone onto the board, refusing files that cannot be played, and keeping the game and its saves.

## Requirements

### Requirement: Load a Game Boy game
The app SHALL send an original Game Boy file from Files to the board and start it.
#### Scenario: Good file
- **WHEN** the player picks a valid original Game Boy file of up to 1 MB
- **THEN** progress shows, the game starts, and it is still there after the board restarts
#### Scenario: Wrong file
- **WHEN** the file is not a Game Boy game, is Color-only, needs unsupported hardware or is over 1 MB
- **THEN** the app says why in plain words and the game already on the board is kept
#### Scenario: Saved progress
- **WHEN** a game with battery saves has saved and the board restarts
- **THEN** the save is still there
