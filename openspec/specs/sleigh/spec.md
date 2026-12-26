# sleigh Specification

## Purpose
Sleigh Run, the built-in bonus game: a one-button Christmas game about flying Santa's sleigh between candy canes.

## Requirements

### Requirement: One-button flying
The board SHALL include a sleigh game that needs only A.
#### Scenario: Flying
- **WHEN** the player presses A
- **THEN** the sleigh climbs, and falls again without another press
#### Scenario: Points
- **WHEN** the sleigh flies through a pair of candy canes
- **THEN** it collects the present there and the score goes up by one
#### Scenario: Crash
- **WHEN** the sleigh hits a candy cane or the ground
- **THEN** the game shows the score and the saved best score, and A starts again
