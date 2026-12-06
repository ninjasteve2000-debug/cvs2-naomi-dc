Your own art for the Vita build. Put any of these here (PNG or JPG, any size), then build again:

  icon0.png     the bubble on the home screen          (made 128x128)
  bg.png        the LiveArea's background              (made 840x500)
  startup.png   the LiveArea's Start button picture    (made 280x158)
  border.png    the edges beside the game's picture    (made 960x544)

Each may be a PNG or a JPEG (bg.png, bg.jpg or bg.jpeg). Each is scaled to fill its size and cut from
the middle, so nothing is stretched: a picture already about that shape works best. A name that isn't
here keeps the build's own art. WebP works too.

To show the WHOLE picture with nothing cut off, add _fit to its name (bg_fit.png, startup_fit.jpg):
it is fitted inside, and the room left at the sides or top is filled with a blurred, darker copy of it.
A _fit file is used before a plain one of the same name.
border.png shows only with pillars on (no pillars = off in cvs2.cfg).

zoom.txt zooms into a picture and picks where (icon0 1.5 0.5,0.5): see the notes in it. The bubble is
128x128, the most the Vita shows; small pictures are sharpened after they are scaled down.
