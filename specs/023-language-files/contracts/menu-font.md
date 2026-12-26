# Contract: Fonts for the active language (spec 023)

## HUD and popup (the mod's own ImGui context, `FontLoader`)

**Font file**, first found:

1. the active language's `font` in `Data/SKSE/Plugins/IntegratedMagics/resources/fonts/` (every font of the mod);
2. the same name in `Data/SKSE/Plugins/Fonts/`;
3. `styles.ini` `[Font] Path` (as today);
4. the bundled `FuturaStd-Book.otf`, then ImGui's font (spec 022 chain).

Steps 3-4 after a named font is missing log, always: `[HUD] FontLoader: language font '<font>' not found, using
'<path>'`.

**Glyphs**: default range + every character of the active language's name and values + the `[Font] Range*` options that
are on. The atlas width is 4096 when more than 256 built code points are at or above U+2E80, else ImGui's choice. The
spec 011 size guard and two-family layout (base, spell names) are unchanged.

**When**: at `kDataLoaded` the font file is read at once (a load event). On a language switch the menu click submits an
`IconDecodeWorker` `FontFile` read and does no file I/O; `PumpIconUploads` hands the bytes to `FontLoader::OnFontBytes`
and the next `RebuildIfNeeded`, before `NewFrame`, rebuilds. Until then the previous font stays (the text switches on
the next frame, the font a few frames later). A language with no font reuses the `[Font] Path` bytes kept from init.
Size: `[Font] Size`.

**Log** (debug): `[HUD] FontLoader: language font '<file|none>' from '<path>', <n> glyph code point(s)`, then the
spec 011 `atlas built` line.

## Settings page (SKSE Menu Framework's context)

At the start of `DrawSettings`, with a language `font`:

```text
const menuFont = GetFont()
if menuFont has every sample glyph: push nothing
PushFont(<font file name>); if GetFont() == menuFont: PushFont(<font stem>)
const bool pushed = GetFont() != menuFont
... draw the page ...
if (pushed) PopFont()
```

- No `return` between the push and the pop (spec 006 pair rule).
- Only the mod's page: the pop runs before `DrawSettings` returns.
- A language with no `font` pushes nothing.
- A refused font is tried again only after a language switch or a change of the framework's current font.

**Glyph notice** (General tab, under the language option): for the current font (pushed or not), if any of the active
language's `sampleGlyphs` has no glyph (`ImFont_FindGlyphNoFallback` returns null), show in built-in English:

> The settings menu font lacks characters of this language. Put `<font>` in Data/SKSE/Plugins/Fonts/ and turn on its
> glyph language in SKSE Menu Framework > Settings (for example "Chinese"), then restart the game.

(Amended 2026-12-25: the font folder is named again, the page needs the file there; see research R1.) The text is never taken from the language file.

**Log** (debug, on change only): `[UI] page font '<font>': pushed=<0|1> as '<name>' glyphs=<ok|missing>`.

## Section name

On a switch, `SKSEMenuFramework::RenameSection(<old SectionName>, <new SectionName>)`. Log (debug): `[UI] section rename
<ok|failed> '<old>' -> '<new>'`; on failure the new name shows at the next launch. The item name
(`SectionItem_Settings`) changes at the next launch.
