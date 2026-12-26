# game-menu Specification

## Purpose
The menu on the board, where the player picks a game and comes back to.

## Requirements

### Requirement: Game menu
The board SHALL offer its games in a menu, on its screen and in the app.
#### Scenario: Pick in the app
- **WHEN** the player taps a game in the app
- **THEN** that game starts on the board
#### Scenario: Pick on the board
- **WHEN** the player moves with the D-pad and presses A in the board's menu
- **THEN** the highlighted game starts
#### Scenario: Leave a game
- **WHEN** the player taps Games in the app while a game runs
- **THEN** the board returns to the menu
