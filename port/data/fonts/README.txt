HD text (Extended > Video > HD Text, setting Video.HDText) draws the game's text from a
font file in this folder, at the screen's resolution. Extended > Video > HD Text Font picks
the font (pd.ini: Video.HDTextFont, a file name here; empty: Handel Gothic):

  Handel Gothic      the font the original game's letters were made from, so the most
                     accurate. It's a commercial font and isn't supplied: put your own
                     copy (.ttf or .otf, with "handel" in its file name) here. Without
                     it, Inter is used.
  Inter              Inter-SemiBold.otf (SIL Open Font License 1.1: Inter-OFL.txt)
  Poppins            Poppins-Medium.ttf (SIL Open Font License 1.1: Poppins-OFL.txt)
  TeX Gyre Adventor  texgyreadventor-bold.otf (GUST Font License:
                     TeXGyreAdventor-GUST-FONT-LICENSE.txt, TeXGyreAdventor-README.txt)

Japanese characters are always drawn from NotoSansCJKjp-Medium-PD.otf (Noto Sans CJK JP
Medium cut down to the game's characters; SIL Open Font License 1.1: NotoSansCJK-OFL.txt),
not a choice in the list; the Latin letters in Japanese text from the font picked.

Any other .ttf or .otf file put here is listed after those, by its file name. The game
still lays its text out with its own letters' widths, so a word takes the same room with
any font.
