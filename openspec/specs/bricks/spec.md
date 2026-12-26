# bricks Specification

## Purpose
Brickfall, the built-in falling bricks game, played with buttons or by tilting the phone.

## Requirements

### Requirement: Falling bricks
The board SHALL include a falling-bricks game with its own name and look.
#### Scenario: Buttons
- **WHEN** the player uses left, right, down, A, B and up
- **THEN** the piece moves, drops faster, turns either way, and drops at once
#### Scenario: Tilt
- **WHEN** tilt is on and the player tilts the phone left or right
- **THEN** the piece moves toward the matching column
#### Scenario: Full row and game over
- **WHEN** a row fills, or the stack reaches the top
- **THEN** the row clears and scores, or the game shows the score and the saved best score and can start again
