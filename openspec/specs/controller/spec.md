# controller Specification

## Purpose
The iPhone app (and the web page) as the controller: its buttons, tilt, connection, and what happens when the phone is lost.

## Requirements

### Requirement: Phone controller
The iPhone app SHALL connect to the board and act as its gamepad.
#### Scenario: Connect
- **WHEN** the app opens near the powered board
- **THEN** it joins the board's Wi-Fi (iOS may ask once) and shows a D-pad, A, B, Start and Select
#### Scenario: Doom layout
- **WHEN** Doom is running
- **THEN** the app shows a stick, Fire, Open, Gun, step left, step right, Menu and Map

### Requirement: Lost connection
The board SHALL release every button and pause when the phone goes away.
#### Scenario: Phone drops off
- **WHEN** nothing arrives from the phone for 5 seconds during a game
- **THEN** all buttons release and the game pauses until the player resumes
