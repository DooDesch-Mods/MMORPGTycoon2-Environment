# MT2 Environment

Day and night, weather you can steer and wet ground for MMORPG Tycoon 2. Your subscribers react to all of it.

> 🛟 **Need help or found a bug?** Get support at [support.doodesch.de/mmorpgtycoon2-environment](https://support.doodesch.de/mmorpgtycoon2-environment).

![The same town by day and by night](listing/day-night.jpg)

Radiance and Waves run in this world too.

> This is an early version. Keep a copy of a save you care about.

## What it does

- The sun rises, moves and sets. At night the moon takes over, and lamps, glowing things and the windows of houses shine.
- Seven kinds of weather change by themselves: clear, cloudy, rain, thunderstorm, snow, fog and wind.
- Rain makes the ground dark and shiny. Puddles grow in it and dry up later. Snow stays on the ground for a while.
- Clouds with depth and soft edges drift over your world and throw shadows. They take the colors of the hour, and lightning lights them from the inside.
- The clouds hang high in the air. While you build, you see only their shadows, the darker light, the rain and the lightning. Zoom far out, and the clouds come into view.
- You make your own clouds: a rain cloud, a thundercloud, a snow cloud or a sunny spot. From above, you see rain and snow fall from them.

Light and sky start from what you have set for each region. The mod never changes those settings.

## What it does to your subscribers

| Weather | Subscribers outside |
| --- | --- |
| Rain, thunderstorm | Walk faster, enjoy the scenery less and want company sooner |
| Snow | Walk slower, enjoy the scenery more |
| Fog | Walk a little slower |
| Clear, cloudy or windy | Enjoy the scenery a little more |
| Sunny spot | Enjoy the scenery much more |
| Night | Want company sooner |

Subscribers in buildings do not notice the weather. Your own clouds count only for the subscribers below them, so a sunny spot helps a dull corner of your world.

## Choose time and weather

Both buttons are in the build bar of the game: **Day and Weather** opens a window, **Clouds** is a tool like the others there. The window is also in the list of mod windows.

- **Time of day:** jump to morning, noon, sunset or midnight, or stop the time.
- **Weather:** choose one kind, or let it change by itself.
- **Make a cloud:** take the **Clouds** tool, choose a kind and click the ground. A circle shows where it will be. Every click makes one cloud, which drifts with the wind for 90 seconds. Up to eight stay at a time.
- **Remove a cloud:** choose **Remove** in the **Clouds** tool and click the circle of the cloud. The demolition tool of the game works too, and **Remove all** in the window takes away every cloud.

Your choice is saved with the world.

## Install

Requires Windows x64, MMORPG Tycoon 2 build 26719430 on Steam, [MT2 Mod Framework](https://www.nexusmods.com/mmorpgtycoon2/mods/25) 0.9.1 or later and a graphics driver with OpenGL 4.2.

1. Install MT2 Mod Framework.
2. Install the Environment ZIP with the [Vortex extension](https://www.nexusmods.com/site/mods/2465), or put the folder `doodesch.environment` into `mods` in your Framework profile.
3. Start the game and load a world.

## Settings

Change them in the in-game Mods window. They apply at once.

| Setting | Default | Meaning |
| --- | --- | --- |
| Day and night | on | Off keeps the light of the game |
| Minutes from one morning to the next | 24 | At normal game speed |
| Share of the night | 0.35 | Part of the day that is night |
| Brightness at night | 1 | |
| Lamps and windows shine at night | on | |
| Weather | on | |
| Minutes until the weather changes | 6 | At normal game speed |
| How often: each kind of weather | | 0 turns a kind off |
| Clouds in the sky | 1 | 0 is none |
| Quality of clouds | Automatic | High, Fast, or Automatic, which gets simpler on a slow graphics card |
| Shadows of clouds | on | |
| Wet ground, puddles and snow on the ground | on | |
| Flashes of lightning | on | Off also stops lightning in the weather. Thunderclouds of your own keep their bolts |
| Visitors react to the weather | on | |
| Tell me when a thunderstorm comes | on | |

## Co-op

Time and weather are only a picture in a co-op session. Subscribers do not react, and what you choose in the window is seen by you alone.

## What the clouds cost

While you build, the clouds are out of view and cost nothing. Zoomed far out, the graphics card needs this time for one picture, measured at 1920x1080 on a recorded picture of the game:

| | GeForce RTX 3070 Laptop | Radeon graphics in the processor |
| --- | --- | --- |
| Clear sky | less than 1 ms | 2 to 4 ms |
| Thunderstorm, High | 1 to 5 ms | 11 to 29 ms |
| Thunderstorm, Automatic | 1 to 3 ms | 6 to 12 ms |
| Eight large clouds of your own, Automatic | 2 to 3 ms | 3 ms |

## For other mods

[include/mt2environment.h](include/mt2environment.h) lets a native mod read the time of day, weather, wind and wetness, set the time and the weather, and make clouds. Lua mods can listen to the event `doodesch.environment:weather`.

## Build

```powershell
cmake -S . -B build -A x64 -DMT2FW_SOURCE=<MT2 Mod Framework source>
cmake --build build --config Release
python tools/package_mod.py
```

## License

See [LICENSE.md](LICENSE.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Unofficial mod, not affiliated with VectorStorm.
