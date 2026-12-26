# Changelog

## 0.3.7

### Changed

- From far above, clouds stand in large, soft heaps. Before, they looked flat, some edges were straight and the surface repeated like tiles.

### Fixed

- Thin snow stays smooth at every zoom. 0.3.6 left some grain at medium distance.

## 0.3.6

### Fixed

- Thin snow no longer turns the land grainy when you zoom out. This also showed in clear weather while the snow melted.

## 0.3.5

### Added

- The Clouds tool has a new choice, Remove. Your clouds show as circles on the ground, the one under your mouse turns red, and a click takes it away.

## 0.3.4

### Fixed

- Clouds stay in view when you zoom out all the way. Before, they disappeared far above the world.
- Clouds keep their shape while you zoom and move the camera. Before, they flickered.

### Changed

- The clear spot around the place you look at is smaller, so you see more of the clouds from above.
- From far above, clouds stand together in wide groups with clear sky between them.
- Clear weather has a few more clouds.

## 0.3.3

### Fixed

- Houses and ground always get the light of the new hour. After a jump in the time of day they could stay bright at night or dark at noon.

## 0.3.2

### Fixed

- Subscribers really walk faster in rain and slower in snow. The game took most of the change back before.
- The button Day and Weather closes the window with a second click, and opens it again after Escape.

### Changed

- Needs MT2 Mod Framework 0.9.1 or later. With 0.9.0 the buttons in the build bar stay empty.

## 0.3.1

### Fixed

- In 0.3.0 the mod did not start in any world. Day, night, weather and clouds are back.

## 0.3.0

### Added

- Clouds have their own button in the build bar of the game. Choose a kind, and a circle on the ground follows your mouse. Every click makes a cloud, until you put the tool away like any other tool of the game.
- A second button opens the window for time and weather.
- The demolition tool of the game takes away a single cloud. The circle of the cloud below your mouse turns red.
- While you place or demolish, circles on the ground show where all your clouds are.
- Placing and removing a cloud plays the sounds of the game.

### Changed

- Needs MT2 Mod Framework 0.9.0 or later.
- The window for time and weather looks like the windows of the game.
- Clouds you remove fade away instead of vanishing at once.
- When you make a ninth cloud, the oldest one fades away.

## 0.2.1

### Changed

- All clouds hang high in the air, as high as the clouds of the game. That includes the clouds you make yourself.
- While you build, no cloud is in the picture. You see their shadows, the darker light, the rain and the lightning. Zoom far out, and the clouds fade in below you.
- From above, rain and snow fall in a veil from your own clouds down to the ground.
- The shadows of clouds have softer edges.
- Rain, snow and bolts start higher above the ground.
- The clouds cost nothing while they are out of view.

Co-op and the walking speed of subscribers in bad weather are the parts to try out next.

## 0.2.0

### Added

- Real clouds in the sky. They have depth, soft edges, a bright side and a dark side, and they slowly change their shape. They turn red at sunset and blue at night, and lightning lights them from the inside.
- The clouds open above the place you look at. They vanish while the camera is at their height.
- Settings for how many clouds are in the sky and for their quality. Automatic quality gets simpler on a slow graphics card.

### Changed

- Your own rain clouds, thunderclouds and snow clouds are drawn the same way.
- The shadow of a cloud lies where the sun throws it.
- The high clouds of the game are hidden while the new ones are on.

## 0.1.3

### Changed

- Rain, thunder and snow clouds look like clouds: round, shaded balls instead of a grey haze. They clear up above the place you look at.
- The shadow of a cloud has a frayed edge.
- The high clouds of the game get dark at night and vanish in bad weather.
- Wet hills no longer shine from far away.

## 0.1.2

### Changed

- Evenings and nights are brighter, and a rainy night stays readable.
- Puddles mirror the sky, are larger and have a wet rim.
- Rain is visible from above.

### Fixed

- The window "Day and Weather" opens.

## 0.1.1

### Fixed

- The mod loads. In 0.1.0 the framework refused it with "Native plugin initialization rejected".

## 0.1.0

### Added

- Day and night with a moving sun, moonlight, and lamps and windows that shine at night.
- Clear, cloudy, rain, thunderstorm, snow, fog and wind, with a setting for how often each one comes.
- Wet ground, puddles, snow on the ground and shadows of clouds.
- A window to choose the time of day and the weather, and to make rain clouds, thunderclouds, snow clouds and sunny spots.
- Subscribers walk faster in rain and slower in snow, enjoy nice weather and look for company at night and in the rain.
- An interface for other mods.
