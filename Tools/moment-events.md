# Moment events

The moment tagger looks for these events in every replay. To add one, write it under "New events". Every new
build of Dolphin starts by reading that list and "Action chains", adds what's new to the tagger, and moves it to
"In the tagger".

## New events

Write each one in your own words, like this. Only the title and "What happens" are needed.

    ### Name of the event
    - What happens: what you see in the match, and what has to be true for it to count
    - More exciting when: what should put it higher in the list
    - Example: a replay file and the time in it, or a description of one

<!-- Add your events below this line. -->


<!-- Add your events above this line. -->

## Action chains

Famous combos from every Smash game, written so that Dolphin can look for them. These are Claude's suggestions. Builds
add them the same way as your events above, so change or delete any row you don't want.

### How to read a chain

| Sign | Meaning |
| --- | --- |
| `a > b` | `b` hits before the opponent can act again, with the same small allowance as "Combo" below. |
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

The last column says what Dolphin needs to find it:

- **Now**: today's recordings are enough, for humans and CPUs.
- **Aim**: recordings store "an aerial" or "a throw", not which one. The stick says which, so the attacker has to be a human
  with a GameCube controller. Recording the exact move would lift that limit.
- **Check**: it should be in the recordings, but none of ours has an example yet, so record one first.

All of them need a match with two fighters, except where it says otherwise.

### Any fighter

| Event | Chain | Also has to be true | Where it comes from | Needs |
| --- | --- | --- | --- | --- |
| Zero to death | `any x3+ > KO` | The opponent had less than 10% before the first hit. | [Every game has them](https://www.ssbwiki.com/0-death). In Smash 64, every fighter does. | Now |
| Chain grab | `throw x3+` | | Big in [Melee and Brawl](https://www.ssbwiki.com/Chaingrab): Sheik, Marth, King Dedede, Ice Climbers. Smash 4 removed it. | Now |
| Ladder | `uair x2+ > uair / up B / B > KO top` | | Meta Knight, Zero Suit Samus and Mario in [Smash 4 and Ultimate](https://www.ssbwiki.com/Combos). | Aim |
| Wall of Pain | `bair / fair x3+ > KO side` | The last hit is past the edge of the stage. | [Jigglypuff in Melee](https://www.ssbwiki.com/Wall_of_pain), made popular by Tetsuya and AOB. | Aim |
| Spike finish | `aerial > dair > KO bottom` | | The [Ken Combo](https://www.ssbwiki.com/Ken_Combo), for everyone else. | Aim |
| Kill throw combo | `throw > any > KO` | | The usual [kill confirm](https://www.ssbwiki.com/KO_combo) since Melee. | Now |
| Tech chase | `any ~ any ~ any` | The opponent was on the ground, teching or rolling before each `~`. | [Melee](https://ssbwiki.com/Tech_chase) Captain Falcon and Sheik, Brawl Snake. | Now |
| Jab lock | `jab / B / down B x2+ > any` | The opponent is lying on the ground during the first part. | [Resets](https://www.ssbwiki.com/Lock) in Melee, locks in Brawl, such as Falco's lasers. In Minus, Fox's Reflector does it. | Check |
| Footstool combo | `any > footstool > any` | | [Brawl](https://www.ssbwiki.com/Footstool), then Greninja, Mewtwo and Peach in Smash 4. In Minus, Taunt does the footstool. | Check |
| Wombo Combo | One opponent takes 75% or more without a chance to act, then `KO` | A match with teams. It doesn't matter who hits. | [Doubles at SCSA West Coast Circuit, 2008](https://www.ssbwiki.com/Wombo_Combo): SilentSpectre and Tang took Zhu from 0% to 77% in about 7 seconds. | Now |

### From Smash 64

| Event | Fighter | Chain | Where it comes from | Needs |
| --- | --- | --- | --- | --- |
| Stairway to Heaven | Captain Falcon | `uair x2+ > up B > KO top` | His [standard way to KO](https://www.ssbwiki.com/Captain_Falcon_(SSB)), also called the Windmill. | Aim |
| Falcon spike | Captain Falcon | `uair > dair > KO bottom` | [Ken's first version](https://www.ssbwiki.com/Ken_Combo) of the Ken Combo. In Minus, his down air always spikes. | Aim |
| Thunderspike | Pikachu | `usmash / utilt > down B > KO top` | A [Pikachu classic](https://www.ssbwiki.com/Thunderspike), and even stronger in Brawl. | Now |
| Greenhouse | Pikachu | `utilt x2+ > bthrow > bair > usmash > down B > KO` | [Isai's combo](https://ssbwiki.com/Greenhouse) around the walls of Hyrule Castle. Very rare anywhere else. | Aim |
| Kirby's up tilts | Kirby | `utilt x3+ > aerial / fsmash / usmash` | His [main combo starter](https://www.ssbwiki.com/Kirby_(SSB)). | Now |
| Double jump drills | Ness | `dair x2+ > any` | [Down airs with canceled double jumps](https://www.ssbwiki.com/Ness_(SSB)) put him 3rd on the first tier list. | Aim |

### From Melee

| Event | Fighter | Chain | Where it comes from | Needs |
| --- | --- | --- | --- | --- |
| Ken Combo | Marth | `fair x1+ > dair > KO bottom` | [Ken Hoang](https://africa.espn.com/esports/story/_/id/18760579/the-origins-ken-combo), named around 2005. | Aim |
| European Ken Combo | Marth | `fair x1+ > up B > KO` | The [PAL version's answer](https://www.ssbwiki.com/Ken_Combo), where the spike was weaker. | Aim |
| Marth's chain grab | Marth | `uthrow x2+ > any > KO` | [Against Fox and Falco](https://www.ssbwiki.com/0-death) on Final Destination. | Aim |
| Pillar | Falco | `dair > down B > dair > down B x0-1` | [Bombsoldier](https://www.ssbwiki.com/Pillar), 2nd to Ken at the Jack Garden Tournament. In Minus, his down air always spikes. | Aim |
| Waveshine | Fox | `down B x1+ > usmash / throw` | [Fox's Reflector](https://ssbwiki.com/Waveshine) into a wavedash. Minus lets him jump out of it and wavedash again. | Now |
| Drillshine | Fox | `dair > down B > any` | The same, starting with the [drill](https://ssbwiki.com/Waveshine). | Aim |
| Shine spike | Fox | `down B > KO side / KO bottom` | [A Reflector off the stage](https://ssbwiki.com/Shine_spiking), against an opponent with less than 60%. One hit is enough here. | Now |
| Up throw, up air | Fox | `uthrow > uair > KO top` | His [bread and butter](https://www.ssbwiki.com/KO_combo). | Aim |
| Space Animal Slayer | Jigglypuff | `uthrow > uair x0-1 > down B > KO` | [Up throw into Rest](https://www.ssbwiki.com/Up_throw_Rest), Hungrybox's famous KO on Fox and Falco. | Aim |
| Rest combo | Jigglypuff | `aerial / B > down B > KO` | [Drill and up air into Rest](https://www.ssbwiki.com/Jigglypuff_(SSBM)). Rollout into Rest is a [Minus](https://www.ssbwiki.com/Brawl-/Character_changes) combo. | Now |
| Sacred Combo | Captain Falcon | `fair > B > KO` | [Knee into Falcon Punch](https://www.ssbwiki.com/Captain_Falcon_(SSBM)), known for being very hard to do. | Aim |
| Stomp to Knee | Captain Falcon | `dair > fair > KO` | For instance [Wizzrobe against Leffen](https://gamersdecide.com/articles/super-smash-bros-best-combos) at Smash Summit 8. | Aim |
| Sheik's down throw | Sheik | `dthrow > fair > KO` | Her [KO after the chain grab](https://www.ssbwiki.com/KO_combo). | Aim |

### From Brawl

| Event | Fighter | Chain | Where it comes from | Needs |
| --- | --- | --- | --- | --- |
| Rufio | Meta Knight | `uair x3+ > up B / B` | [Up airs into Shuttle Loop or Mach Tornado](https://ssbwiki.com/Rufio). In Minus, his down tilt starts it at any damage. | Aim |
| Gonzo combo | Kirby | `fthrow > uair > utilt > bair` | [38% from one throw](https://www.ssbwiki.com/Combos). | Aim |
| Falco's chain grab | Falco | `dthrow x2+ > dash attack / usmash / dair` | [Over 60%](https://www.ssbwiki.com/Combos) from one grab, or a spike at the edge. | Aim |
| Tilt lock | Sheik | `ftilt x3+ > any` | [50% and more](https://ssbwiki.com/Sheik_(SSBB)) on heavy fighters. | Now |
| Snake's mind games | Snake | `dthrow ~ dthrow / utilt` | [Guess where they roll](https://ssbwiki.com/Tech_chase). | Aim |
| Double stun | Zero Suit Samus | `dsmash x1+ > bair / down B > KO` | A [KO from about 120%](https://www.ssbwiki.com/KO_combo), or earlier with Flip Jump near the edge. | Aim |
| Choke chain | Ganondorf | `side B ~ side B` | [Flame Choke](https://ssbwiki.com/Flame_Wave), and a right guess every time. | Now |
| Ganoncide | Ganondorf | `side B > KO bottom` | [Both fall](https://ssbwiki.com/Flame_Wave): Ganondorf is KO'd within 1 second too. | Now |

### From Smash 4 and Ultimate

| Event | Fighter | Chain | Where it comes from | Needs |
| --- | --- | --- | --- | --- |
| Hoo-Hah | Diddy Kong | `dthrow > uair x1+ > KO` | [The crowd's shout](https://amp.knowyourmeme.com/memes/hoo-hah) in January 2015. A patch weakened it that April. | Aim |
| Ding-Dong | Donkey Kong | `uthrow > uair > KO` | [Carry, throw, up air](https://kotaku.com/top-smash-player-lands-perfect-donkey-kong-combo-1794998703), here by Mew2King in 2017. Carrying may use other actions than a normal throw. | Check |
| Koo-pa | Bowser | `uthrow > uair > KO` | [Smash 4](https://www.ssbwiki.com/Combos) at high damage. | Aim |
| Beep-Boop | R.O.B. | `dthrow > uair > KO` | [Smash 4](https://www.ssbwiki.com/KO_combo), from about 160%. | Aim |
| Boost Kick ladder | Zero Suit Samus | `dthrow x0-1 > uair x1+ > up B > KO top` | [Up airs into Boost Kick](https://ssbwiki.com/Zero_Suit_Samus_(SSB4)), from about 50%. | Aim |
| Ally Combo | Mario | `uthrow > dair > fair / uair / up B` | [Named after Ally](https://ssbwiki.com/Ally_Combo), the best Mario of Smash 4. | Aim |
| Mario ladder | Mario | `utilt / dthrow > uair x2+ > up B > KO top` | [Smash 4](https://www.ssbwiki.com/Combos), and [Ultimate](https://www.ssbwiki.com/0-death) too. | Aim |
| Luigi's zero to death | Luigi | `dthrow > aerial x2+ > up B > KO` | Strongest in [early Ultimate](https://www.ssbwiki.com/0-death). His Minus down throw flies sideways, so it may be rare. | Aim |
| Falcon's full course | Captain Falcon | `dthrow > nair x1+ > uair > fair` | [Ultimate](https://www.ssbwiki.com/Combos). | Aim |
| Judgement day | Mr. Game & Watch | `dthrow > side B > KO` | [Down throw into Judge](https://www.ssbwiki.com/Combos), hoping for a 9. | Aim |
| Waft combo | Wario | `any > down B > KO` | [From 0% in Ultimate](https://www.ssbwiki.com/0-death), with enough gas. | Now |

### Left out, and why

- Wobbling, hand-offs and King Dedede's infinite: Minus took out the [Ice Climbers' endless throws and Dedede's chain
  throw](https://www.ssbwiki.com/Brawl-/Character_changes). "Chain grab" catches what's left.
- Banana locks, turnips and bombs: recordings don't store items.
- Fighters who aren't in Minus. If someone else does the same, Greninja's combos count as "Footstool combo", and Bayonetta's, Kazuya's and Steve's as
  "Zero to death".
- Project M: no combo with a well sourced name and move order turned up. If you know some, add them above.

Most rows come from SmashWiki, which players write themselves, and the chains are simplified from it. Nobody has tried yet
which of them really connect in Minus. A first trial with our five recordings of two fighters could read chains such as
`dsmash > fair > KO`, but those short matches had none of the combos with a name.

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

It can't see who hit whom, with which move, how hard a hit launched someone, or items and projectiles. With two fighters,
the first two can mostly be worked out from what the attacker is doing, as in "Action chains". Any other event that
needs one of these also needs a change to what replays record, and then it only works for matches recorded after that.
An event like that stays under "New events", with a note on what it's waiting for.

## Notes for whoever makes the build

- Do this before each build, on the newest version of this file on `claude/project-thread-wbezry`.
- Finding and ranking: `Source/Core/Core/MinusReplay/ReplayMoments.cpp`. Names and filters in the window:
  `Source/Core/DolphinQt/MinusReplayMoments.cpp`. Tests: `MinusReplayMomentsTest` in `Source/UnitTests/Core/MinusReplay`.
- The attacker's action says which move it is (hexadecimal): 24 jab, 26 dash attack, 27 `ftilt`, 28 `utilt`, 29 `dtilt`,
  2C `fsmash`, 2F `dsmash`, 32 `usmash`, 33 any aerial, 34 and 36 grab, 3A pummel, 3C any throw, 112 `B`, 113 `side B`, 114 `up B`,
  115 `down B`. Fighters have their own actions from 116 on, for later parts of a special. Seen in our recordings, except
  3A. From a [list for Brawl](https://smashboards.com/threads/more-complete-action-id-list.239768/), not seen yet: 67 footstool.
- For the aim, take the stick or C-stick from the frames just before the aerial or throw starts, and the side that the
  fighter is facing. An aerial without a direction is a `nair`.
- For "Tech chase", check that the opponent really was on the ground. Without that, it matches far too often.
- Give each new event a test, and try it on real replays.
- Move the finished event to the table in the same commit. If something is unclear, leave it under "New events", write
  the question below it, and ask.
