# The home page's video (no ffmpeg needed)

The reel is a real WebM (VP9), recorded by the browser itself: `index.html` draws frames into a canvas
at 15 fps and records it with MediaRecorder, then sends the file to `serve.py`, which saves `out.webm`.

1. Put the frames as `f/0000.jpg` ... `f/0239.jpg` (1280x720) beside these two files (in a scratch copy).
2. `python serve.py <that folder>` (port 8731), open `http://127.0.0.1:8731/index.html` in Edge or Chrome
   (headless works: `msedge --headless=new --autoplay-policy=no-user-gesture-required <url>`).
3. About 16 s later `out.webm` appears: copy it to `site/media/hero.webm`, and frame 0 to `hero_poster.jpg`.

The frame count and rate are at the top of `index.html` (clips recorded at every frame: FPS = 30).
