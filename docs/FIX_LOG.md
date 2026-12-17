# Fixes from play testing

What the user reported while testing toward 1.0, and what was done. Newest last. "Published" means it is in
the draft release's apps; until then a fix is in the development build only.

| Date | Reported | Cause | Fix | Seen working | Published |
|---|---|---|---|---|---|
| 2026-12-16 | The Xbox save dialog after trivia | Our check ran before the game took the frame's time off the answer timer, so the game asked first | Silent save, as everywhere else (`hitz_autosave_trivia`) | The trivia screen opened directly, old and new compared; not yet after a full match | no |
| 2026-12-16 | Montreal's fan shirts: chest stripe far too high | Chest bands were placed by the hem stripes' scale | Chest bands stay behind the logo; hems dip as on the 2003 shirts; clean collars; shoulder patches (`jerseys.paint_fan`). The mod `nhl-2026-27` updated; export its .hitzmod again | Pictures of all 32 teams; not yet on the crowd in a match | no |
| 2026-12-16 | Options > Movies plays stretched over the wide screen | The wide menus stretch whatever is as wide as the 4:3 screen | Full-screen movies play in 4:3 with black sides (`full_movie_tex`) | Making Of played and left in the development build | no |
| 2026-12-17 | Windows: the save icon on from the title screen, through part of an exhibition match, until the game was closed; only the first time(s) on a new install | Not found: fresh installs (development and release builds, with and without the NHL mod) never showed it. One flaw found that fits "from the title": before the first save the icon's timer was compared with 0, which reads as "still saving" on a PC more than 24.8 days since its last restart | The timer check fixed; and the icon now goes off when no save has run for 20 s, with a log line (`hitz_autosave_active`) | A normal save: icon in, pulsing, out; none at boot or title. Not reproduced, so not confirmed | no |
