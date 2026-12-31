# Moment events

The moment tagger looks for these events in every replay. To add one, write it under "New events". Every new
build of Dolphin starts by reading that list, adds what's new to the tagger, and moves it to "In the tagger".

## New events

Write each one in your own words, like this. Only the title and "What happens" are needed.

    ### Name of the event
    - What happens: what you see in the match, and what has to be true for it to count
    - More exciting when: what should put it higher in the list
    - Example: a replay file and the time in it, or a description of one

<!-- Add your events below this line. -->


<!-- Add your events above this line. -->

## In the tagger

| Event | What counts | More exciting when |
| --- | --- | --- |
| KO | A fighter is KO'd within 5 seconds of being hit. | The combo before it did more damage, the fighter had little damage, or it was their last stock |
| Clutch KO * | A KO by a player who has 120% or more. | Same as a KO, plus a bonus |
| Comeback * | A player who was at least 150% behind takes the last stock. A stock counts as 100%. | They were further behind |
| Double KO | Two fighters are KO'd within 1 second of each other. | Same as the better of the two KOs, plus a bonus |
| Combo | Two or more hits in a row for 25% or more, without a chance to act in between, and no KO. | It did more damage |
| Close call | A fighter gets far off the stage and makes it back. | They were further away, or had more damage |
| Self-destruct | A fighter is KO'd without being hit in the 5 seconds before it. | It was their last stock |

\* Only in matches with two fighters, because replays don't say who hit whom.

## What the tagger can see

- On every frame, for every fighter: position, direction, damage, stocks, and what the fighter is doing (its action).
- Every stick and button that a human player used.
- Characters, stage, rules, which items are on, and how long the match has been going.

It can't see who hit whom, with which move, how hard a hit launched someone, or items and projectiles. An event that
needs one of these also needs a change to what replays record, and then it only works for matches recorded after that.
An event like that stays under "New events", with a note on what it's waiting for.

## Notes for whoever makes the build

- Do this before each build, on the newest version of this file on `claude/project-thread-wbezry`.
- Finding and ranking: `Source/Core/Core/MinusReplay/ReplayMoments.cpp`. Names and filters in the window:
  `Source/Core/DolphinQt/MinusReplayMoments.cpp`. Tests: `MinusReplayMomentsTest` in `Source/UnitTests/Core/MinusReplay`.
- Give each new event a test, and try it on real replays.
- Move the finished event to the table in the same commit. If something is unclear, leave it under "New events", write
  the question below it, and ask.
