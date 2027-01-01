# Moment events

The moment tagger looks for these events in every replay. To add one, write it under "New events". Every new
build of Dolphin starts by reading that list, adds what's new to the tagger, and moves it to "In the tagger". If you
change or delete something under "In the tagger" or "Action chains", the next build follows that too.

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

\* With three or four fighters, these need a recording made with version 1.3.0 or newer, because older ones don't say who
hit whom. See "Older recordings" below. In a comeback, a team counts together, and only the last KO of the match can be one.

## Action chains

Famous combos from every Smash game, suggested by Claude. They're all in the tagger since January 1, 2027. In the list of
moments, the name of the combo replaces "KO" or "Combo", and "Famous combos" shows only these.

### How to read a chain

| Sign | Meaning |
| --- | --- |
| `a > b` | `b` hits before the opponent can act again, with the same small allowance as "Combo" above. |
| `a ~ b` | The opponent could act, tech or roll, and `b` still hits within 1 second. That's a read. |
| `a / b` | Either one, for that step. |
| `x2+` | The whole step, twice or more in a row. `x1+` is once or more, `x0-1` is optional. |
| `KO` | The opponent is KO'd within 5 seconds of the last hit. `KO top`, `KO side` and `KO bottom` say where. |

- Moves: `jab`, `dash attack`, `ftilt`, `utilt`, `dtilt`, `fsmash`, `usmash`, `dsmash`, the aerials `nair`, `fair`, `bair`, `uair`
  and `dair`, the throws `fthrow`, `bthrow`, `uthrow` and `dthrow`, `footstool`, and the specials `B`, `side B`, `up B` and `down B`.
  `aerial`, `throw` and `any` stand for any move of that kind.
- A move that hits several times counts once. The grab before a throw isn't written. One other hit between two steps is fine.
- If several chains fit, the one with a fighter's name wins over "any fighter", then the longer one. It replaces the plain
  "KO" or "Combo", so nothing is listed twice.
- **More exciting when**, for all of them: it ends in a KO, does more damage, has more hits, starts at a lower damage, or
  happens off the stage. A chain with a name gets a bonus.
- All hits of a chain have to be by the same player. What others do in between doesn't matter.

Recordings since version 1.3.0 store the exact move and who did it, so chains are found for humans and CPUs, with two, three
or four fighters. The last column says what older recordings have:

- **Everyone**: humans and CPUs, in matches with two fighters.
- **Humans**: the same, but only for humans. Older recordings store "an aerial" or "a throw", not which one. The direction that
  the player pressed says which, and recordings don't have that for CPUs.
- **Unproven**: none of our recordings has an example yet, and part of it is a guess, also in new recordings. If you do one
  and it isn't found, tell Claude the replay and the time.

### Any fighter

| Event | Chain | Also has to be true | Where it comes from | In older recordings |
| --- | --- | --- | --- | --- |
| Zero to death | `any x3+ > KO` | The opponent had less than 10% before the first hit. | [Every game has them](https://www.ssbwiki.com/0-death). In Smash 64, every fighter does. | Everyone |
| Chain grab | `throw x3+` | | Big in [Melee and Brawl](https://www.ssbwiki.com/Chaingrab): Sheik, Marth, King Dedede, Ice Climbers. Smash 4 removed it. | Everyone |
| Ladder | `uair x2+ > uair / up B / B > KO top` | | Meta Knight, Zero Suit Samus and Mario in [Smash 4 and Ultimate](https://www.ssbwiki.com/Combos). | Humans |
| Wall of Pain | `bair / fair x3+ > KO side` | The last hit is past the edge of the stage. | [Jigglypuff in Melee](https://www.ssbwiki.com/Wall_of_pain), made popular by Tetsuya and AOB. | Humans |
| Spike finish | `aerial > dair > KO bottom` | | The [Ken Combo](https://www.ssbwiki.com/Ken_Combo), for everyone else. | Humans |
| Kill throw combo | `throw > any > KO` | | The usual [kill confirm](https://www.ssbwiki.com/KO_combo) since Melee. | Everyone |
| Tech chase | `any ~ any ~ any` | The opponent was on the ground, teching or rolling before each `~`. | [Melee](https://ssbwiki.com/Tech_chase) Captain Falcon and Sheik, Brawl Snake. | Everyone |
| Jab lock | `jab / B / down B x2+ > any` | The opponent is lying on the ground during the first part. | [Resets](https://www.ssbwiki.com/Lock) in Melee, locks in Brawl, such as Falco's lasers. In Minus, Fox's Reflector does it. | Unproven |
| Footstool combo | `any > footstool > any` | | [Brawl](https://www.ssbwiki.com/Footstool), then Greninja, Mewtwo and Peach in Smash 4. In Minus, Taunt does the footstool. | Unproven |
| Wombo Combo | One opponent takes 75% or more without a chance to act, then `KO` | A match with teams. It doesn't matter who hits, but one player alone isn't enough if the recording says who it was. | [Doubles at SCSA West Coast Circuit, 2008](https://www.ssbwiki.com/Wombo_Combo): SilentSpectre and Tang took Zhu from 0% to 77% in about 7 seconds. | Everyone |

### From Smash 64

| Event | Fighter | Chain | Where it comes from | In older recordings |
| --- | --- | --- | --- | --- |
| Stairway to Heaven | Captain Falcon | `uair x2+ > up B > KO top` | His [standard way to KO](https://www.ssbwiki.com/Captain_Falcon_(SSB)), also called the Windmill. | Humans |
| Falcon spike | Captain Falcon | `uair > dair > KO bottom` | [Ken's first version](https://www.ssbwiki.com/Ken_Combo) of the Ken Combo. In Minus, his down air always spikes. | Humans |
| Thunderspike | Pikachu | `usmash / utilt > down B > KO top` | A [Pikachu classic](https://www.ssbwiki.com/Thunderspike), and even stronger in Brawl. | Everyone |
| Greenhouse | Pikachu | `utilt x2+ > bthrow > bair > usmash > down B > KO` | [Isai's combo](https://ssbwiki.com/Greenhouse) around the walls of Hyrule Castle. Very rare anywhere else. | Humans |
| Kirby's up tilts | Kirby | `utilt x3+ > aerial / fsmash / usmash` | His [main combo starter](https://www.ssbwiki.com/Kirby_(SSB)). | Everyone |
| Double jump drills | Ness | `dair x2+ > any` | [Down airs with canceled double jumps](https://www.ssbwiki.com/Ness_(SSB)) put him 3rd on the first tier list. | Humans |

### From Melee

| Event | Fighter | Chain | Where it comes from | In older recordings |
| --- | --- | --- | --- | --- |
| Ken Combo | Marth | `fair x1+ > dair > KO bottom` | [Ken Hoang](https://africa.espn.com/esports/story/_/id/18760579/the-origins-ken-combo), named around 2005. | Humans |
| European Ken Combo | Marth | `fair x1+ > up B > KO` | The [PAL version's answer](https://www.ssbwiki.com/Ken_Combo), where the spike was weaker. | Humans |
| Marth's chain grab | Marth | `uthrow x2+ > any > KO` | [Against Fox and Falco](https://www.ssbwiki.com/0-death) on Final Destination. | Humans |
| Pillar | Falco | `dair > down B > dair > down B x0-1` | [Bombsoldier](https://www.ssbwiki.com/Pillar), 2nd to Ken at the Jack Garden Tournament. In Minus, his down air always spikes. | Humans |
| Waveshine | Fox | `down B x1+ > usmash / throw` | [Fox's Reflector](https://ssbwiki.com/Waveshine) into a wavedash. Minus lets him jump out of it and wavedash again. | Everyone |
| Drillshine | Fox | `dair > down B > any` | The same, starting with the [drill](https://ssbwiki.com/Waveshine). | Humans |
| Shine spike | Fox | `down B > KO side / KO bottom` | [A Reflector off the stage](https://ssbwiki.com/Shine_spiking), against an opponent with less than 60%. One hit is enough here. | Everyone |
| Up throw, up air | Fox | `uthrow > uair > KO top` | His [bread and butter](https://www.ssbwiki.com/KO_combo). | Humans |
| Space Animal Slayer | Jigglypuff | `uthrow > uair x0-1 > down B > KO` | [Up throw into Rest](https://www.ssbwiki.com/Up_throw_Rest), Hungrybox's famous KO on Fox and Falco. | Humans |
| Rest combo | Jigglypuff | `aerial / B > down B > KO` | [Drill and up air into Rest](https://www.ssbwiki.com/Jigglypuff_(SSBM)). Rollout into Rest is a [Minus](https://www.ssbwiki.com/Brawl-/Character_changes) combo. | Everyone |
| Sacred Combo | Captain Falcon | `fair > B > KO` | [Knee into Falcon Punch](https://www.ssbwiki.com/Captain_Falcon_(SSBM)), known for being very hard to do. | Humans |
| Stomp to Knee | Captain Falcon | `dair > fair > KO` | For instance [Wizzrobe against Leffen](https://gamersdecide.com/articles/super-smash-bros-best-combos) at Smash Summit 8. | Humans |
| Sheik's down throw | Sheik | `dthrow > fair > KO` | Her [KO after the chain grab](https://www.ssbwiki.com/KO_combo). | Humans |

### From Brawl

| Event | Fighter | Chain | Where it comes from | In older recordings |
| --- | --- | --- | --- | --- |
| Rufio | Meta Knight | `uair x3+ > up B / B` | [Up airs into Shuttle Loop or Mach Tornado](https://ssbwiki.com/Rufio). In Minus, his down tilt starts it at any damage. | Humans |
| Gonzo combo | Kirby | `fthrow > uair > utilt > bair` | [38% from one throw](https://www.ssbwiki.com/Combos). | Humans |
| Falco's chain grab | Falco | `dthrow x2+ > dash attack / usmash / dair` | [Over 60%](https://www.ssbwiki.com/Combos) from one grab, or a spike at the edge. | Humans |
| Tilt lock | Sheik | `ftilt x3+ > any` | [50% and more](https://ssbwiki.com/Sheik_(SSBB)) on heavy fighters. | Everyone |
| Snake's mind games | Snake | `dthrow ~ dthrow / utilt` | [Guess where they roll](https://ssbwiki.com/Tech_chase). | Humans |
| Double stun | Zero Suit Samus | `dsmash x1+ > bair / down B > KO` | A [KO from about 120%](https://www.ssbwiki.com/KO_combo), or earlier with Flip Jump near the edge. | Humans |
| Choke chain | Ganondorf | `side B ~ side B` | [Flame Choke](https://ssbwiki.com/Flame_Wave), and a right guess every time. | Everyone |
| Ganoncide | Ganondorf | `side B > KO bottom` | [Both fall](https://ssbwiki.com/Flame_Wave): Ganondorf is KO'd within 1 second too. | Unproven |

### From Smash 4 and Ultimate

| Event | Fighter | Chain | Where it comes from | In older recordings |
| --- | --- | --- | --- | --- |
| Hoo-Hah | Diddy Kong | `dthrow > uair x1+ > KO` | [The crowd's shout](https://amp.knowyourmeme.com/memes/hoo-hah) in January 2015. A patch weakened it that April. | Humans |
| Ding-Dong | Donkey Kong | `uthrow > uair > KO` | [Carry, throw, up air](https://kotaku.com/top-smash-player-lands-perfect-donkey-kong-combo-1794998703), here by Mew2King in 2017. Only a normal up throw counts for now, not one while carrying. | Unproven |
| Koo-pa | Bowser | `uthrow > uair > KO` | [Smash 4](https://www.ssbwiki.com/Combos) at high damage. | Humans |
| Beep-Boop | R.O.B. | `dthrow > uair > KO` | [Smash 4](https://www.ssbwiki.com/KO_combo), from about 160%. | Humans |
| Boost Kick ladder | Zero Suit Samus | `dthrow x0-1 > uair x1+ > up B > KO top` | [Up airs into Boost Kick](https://ssbwiki.com/Zero_Suit_Samus_(SSB4)), from about 50%. | Humans |
| Ally Combo | Mario | `uthrow > dair > fair / uair / up B` | [Named after Ally](https://ssbwiki.com/Ally_Combo), the best Mario of Smash 4. | Humans |
| Mario ladder | Mario | `utilt / dthrow > uair x2+ > up B > KO top` | [Smash 4](https://www.ssbwiki.com/Combos), and [Ultimate](https://www.ssbwiki.com/0-death) too. | Humans |
| Luigi's zero to death | Luigi | `dthrow > aerial x2+ > up B > KO` | Strongest in [early Ultimate](https://www.ssbwiki.com/0-death). His Minus down throw flies sideways, so it may be rare. | Humans |
| Falcon's full course | Captain Falcon | `dthrow > nair x1+ > uair > fair` | [Ultimate](https://www.ssbwiki.com/Combos). | Humans |
| Judgement day | Mr. Game & Watch | `dthrow > side B > KO` | [Down throw into Judge](https://www.ssbwiki.com/Combos), hoping for a 9. | Humans |
| Waft combo | Wario | `any > down B > KO` | [From 0% in Ultimate](https://www.ssbwiki.com/0-death), with enough gas. | Everyone |

### Left out, and why

- Wobbling, hand-offs and King Dedede's infinite: Minus took out the [Ice Climbers' endless throws and Dedede's chain
  throw](https://www.ssbwiki.com/Brawl-/Character_changes). "Chain grab" catches what's left.
- Banana locks, turnips and bombs: recordings say that an item hit, but not which one.
- Fighters who aren't in Minus. If someone else does the same, Greninja's combos count as "Footstool combo", and Bayonetta's, Kazuya's and Steve's as
  "Zero to death".
- Project M: no combo with a well sourced name and move order turned up. If you know some, add them above.

Most rows come from SmashWiki, which players write themselves, and the chains are simplified from it. Nobody has tried yet
which of them really connect in Minus. Our five short recordings of two fighters have only one of them, a "Tech chase" that
goes `up B ~ nair ~ dsmash > fair > KO`. The others were only tried with made-up matches.

## What the tagger can see

- On every frame, for every fighter: position, direction, damage, stocks, and what the fighter is doing (its action).
- Since version 1.3.0, also the exact move (its animation, and how far along it is), who hit the fighter last, and
  whether that was the other fighter directly, a projectile, an item or the stage.
- Every stick and button that a human player used.
- Characters, stage, rules, which items are on, and how long the match has been going.

It can't see how hard a hit launched someone, which item or projectile hit, or where those are. Any other event that needs
one of these also needs a change to what replays record, and then it only works for matches recorded after that. An event
like that stays under "New events", with a note on what it's waiting for.

### Older recordings

Recordings from before version 1.3.0 (January 2, 2027) still open, and have the same moments as before. They don't say who
hit whom, or with which move. With two fighters, both are worked out from what the attacker is doing.

## Notes for whoever makes the build

- Do this before each build, on the newest version of this file on `claude/project-thread-wbezry`.
- Finding and ranking: `Source/Core/Core/MinusReplay/ReplayMoments.cpp`. Names and filters in the window:
  `Source/Core/DolphinQt/MinusReplayMoments.cpp`. Tests: `MinusReplayMomentsTest` in `Source/UnitTests/Core/MinusReplay`.
- Chains: `FAMOUS_CHAINS` in `Source/Core/Core/MinusReplay/ReplayChains.cpp` has the same rows, written the same way, so
  adding or removing one is one line there and one here. The test `EveryFamousChain` does each of them once. Its count of
  chains has to change too. "Wombo Combo" is in `ReplayMoments.cpp`, because it isn't about moves.
- `ReplayChains.cpp` also reads which move hit: the attacker's action says which kind it is, and for aerials and throws,
  the animation says which one. In older recordings, it's the input that the game got just before it. A projectile counts as
  the attacker's last special, and an item as an unknown move.
- The numbers for footstools, Flame Choke and the animations, and the places in the game's memory for the new fields, are from
  [BrawlHeaders](https://github.com/Sammi-Husky/BrawlHeaders). They haven't been seen in a real match yet. If the game says
  something that makes no sense, it's recorded as unknown, and the moments are found as in older recordings.
- A tilt that's repeated without any pause counts as one move in older recordings.
- Give each new event a test, and try it on real replays.
- Move the finished event to the table in the same commit. If something is unclear, leave it under "New events", write
  the question below it, and ask.
