# nes-loading Specification

## Purpose
Loading and playing NES game files the same way as Game Boy files.

## Requirements

### Requirement: Play an NES game
The app SHALL send a supported NES file from Files to the board and start it.
#### Scenario: Good file
- **WHEN** the player picks a supported `.nes` file
- **THEN** progress shows, the game starts, and it is still there after the board restarts
#### Scenario: Right speed
- **WHEN** a supported game plays
- **THEN** the game itself runs at normal speed, and the picture updates at least 20 times a second
#### Scenario: Unsupported file
- **WHEN** the file is damaged, too big or uses an unsupported cartridge type
- **THEN** the app says why in plain words and the game already on the board is kept
